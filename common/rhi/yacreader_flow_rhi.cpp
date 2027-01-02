#include "yacreader_flow_rhi.h"

#include <QExposeEvent>
#include <QFile>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QPainter>
#include <QPlatformSurfaceEvent>
#include <QScopedValueRollback>
#include <QScreen>
#if defined(YACREADER_RHI_PERF)
#include <QElapsedTimer>
#endif
#include <algorithm>
#include <cmath>

static QShader getShader(const QString &name)
{
    QFile f(name);
    return f.open(QIODevice::ReadOnly) ? QShader::fromSerialized(f.readAll()) : QShader();
}

namespace {
// The animation steps of the presets are for frames of this duration
constexpr double presetFrameMs = 16.0;
// A longer pause must not make the covers jump
constexpr double maxFrameMs = 100.0;

float stepForFrames(float step, double frames)
{
    return static_cast<float>(1.0 - std::pow(1.0 - std::min(step, 1.0f), frames));
}

QString rhiBackendDisplayName(QRhi::Implementation implementation)
{
    switch (implementation) {
    case QRhi::Null:
        return QStringLiteral("Null");
    case QRhi::Vulkan:
        return QStringLiteral("Vulkan");
    case QRhi::OpenGLES2: // also used for desktop OpenGL
        return QStringLiteral("OpenGL");
    case QRhi::D3D11:
        return QStringLiteral("Direct3D 11");
    case QRhi::D3D12:
        return QStringLiteral("Direct3D 12");
    case QRhi::Metal:
        return QStringLiteral("Metal");
    }
    return QStringLiteral("Unknown");
}

}

/*Constructor*/
YACReaderFlow3D::YACReaderFlow3D(struct Preset p)
    : QWindow(),
      numObjects(0),
      lazyPopulateObjects(-1),
      pendingCurrentIndex(-1),
      showMarks(true),
      hasBeenInitialized(false),
      backgroundColor(Qt::black),
      textColor(Qt::white),
      flowRightToLeft(false)
{
#if defined(Q_OS_WIN)
    setSurfaceType(QSurface::Direct3DSurface);
#elif defined(Q_OS_MACOS)
    setSurfaceType(QSurface::MetalSurface);
#else
    // With OpenGL the swap chain renders to the window's default framebuffer, so
    // depth/stencil and MSAA must be requested in the surface format.
    setSurfaceType(QSurface::OpenGLSurface);
    QSurfaceFormat surfaceFormat = QSurfaceFormat::defaultFormat();
    surfaceFormat.setDepthBufferSize(24);
    surfaceFormat.setStencilBufferSize(8);
    surfaceFormat.setSamples(4);
    setFormat(surfaceFormat);
#endif
    updateCount = 0;
    config = p;
    currentSelected = 0;

    centerPos.x = 0.f;
    centerPos.y = 0.f;
    centerPos.z = 1.f;
    centerPos.rot = 0.f;

    shadingTop = 0.8f;
    shadingBottom = 0.02f;
    reflectionUp = 0.0f;
    reflectionBottom = 0.33f;

    setBackgroundColor(Qt::black);

    numObjects = 0;
    viewRotate = 0.f;
    viewRotateActive = 0;
    stepBackup = config.animationStep / config.animationSpeedUp;

    timerId = -1;
    connect(this, &QWindow::screenChanged, this, [this] {
        if (timerId != -1) {
            stopAnimationTimer();
            startAnimationTimer();
        }
    });
}

YACReaderFlow3D::~YACReaderFlow3D()
{
    stopAnimationTimer();

    // Clean up image textures (not owned by Scene)
    for (int i = 0; i < numObjects; i++) {
        if (images[i].texture && images[i].texture != scene.defaultTexture.get()) {
            delete images[i].texture;
        }
    }
    images.clear();
    numObjects = 0;

    // Release all RHI resources
    scene.reset();
    releaseRhi();
}

void YACReaderFlow3D::timerEvent(QTimerEvent *event)
{
    if (timerId == event->timerId())
        requestRender();
}

void YACReaderFlow3D::startAnimationTimer()
{
    if (timerId == -1)
        timerId = startTimer(frameInterval(), Qt::PreciseTimer);
}

int YACReaderFlow3D::frameInterval() const
{
    const qreal refreshRate = screen() ? screen()->refreshRate() : 0.0;
    return std::max(1, static_cast<int>(1000.0 / (refreshRate > 0.0 ? refreshRate : 60.0)));
}

void YACReaderFlow3D::stopAnimationTimer()
{
    if (timerId != -1) {
        killTimer(timerId);
        timerId = -1;
    }
    animationClock.invalidate();
}

void YACReaderFlow3D::initializeScene(QRhiCommandBuffer *cb)
{
    if (m_rhi == nullptr)
        return;

    // Helper to get or create resource update batch
    auto getResourceBatch = [this]() {
        if (scene.resourceUpdates == nullptr)
            scene.resourceUpdates = m_rhi->nextResourceUpdateBatch();
        return scene.resourceUpdates;
    };

    // Initialize default texture from image
    if (!scene.defaultTexture) {
        QImage defaultImage = QImage(":/images/defaultCover.png").convertToFormat(QImage::Format_RGBA8888);

        scene.defaultTexture.reset(m_rhi->newTexture(QRhiTexture::RGBA8, defaultImage.size(), 1, QRhiTexture::MipMapped | QRhiTexture::UsedWithGenerateMips));
        scene.defaultTexture->create();
        getResourceBatch()->uploadTexture(scene.defaultTexture.get(), defaultImage);
        getResourceBatch()->generateMips(scene.defaultTexture.get());
        qDebug() << "YACReaderFlow3D: Created defaultTexture" << defaultImage.size();

        // After a device loss the cover textures are gone; show the default cover until the
        // loader uploads them again (releaseRhi() marks every cover as not loaded).
        for (auto &image : images) {
            if (!image.texture)
                image.texture = scene.defaultTexture.get();
        }
    }

    if (ribbonTexturesDirty || (!readRibbonImage.isNull() && !scene.markTexture) || (!readingRibbonImage.isNull() && !scene.readingTexture))
        syncRibbonTextures(getResourceBatch());

    // Create vertex buffer (quad geometry)
    if (!scene.vertexBuffer) {
        // Use a triangle list (two triangles = 6 vertices) because some RHI backends
        // don't support TriangleFan. Each vertex: x,y,z,u,v (5 floats).
        scene.vertexBuffer.reset(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, 6 * 5 * sizeof(float)));
        scene.vertexBuffer->create();

        // Two triangles forming a quad (triangle list):
        // Tri 1: bottom-left, bottom-right, top-right
        // Tri 2: bottom-left, top-right, top-left
        float vertices[] = {
            // Position (x, y, z), TexCoord (u, v)
            -0.5f, -0.5f, 0.0f, 0.0f, 1.0f, // Bottom-left
            0.5f, -0.5f, 0.0f, 1.0f, 1.0f, // Bottom-right
            0.5f, 0.5f, 0.0f, 1.0f, 0.0f, // Top-right

            -0.5f, -0.5f, 0.0f, 0.0f, 1.0f, // Bottom-left
            0.5f, 0.5f, 0.0f, 1.0f, 0.0f, // Top-right
            -0.5f, 0.5f, 0.0f, 0.0f, 0.0f // Top-left
        };

        getResourceBatch()->uploadStaticBuffer(scene.vertexBuffer.get(), vertices);
    }

    // Initialize alignment for uniform buffers
    if (scene.alignedUniformSize == 0) {
        scene.alignedUniformSize = m_rhi->ubufAligned(sizeof(UniformData));
    }

    // Create sampler with trilinear filtering
    if (!scene.sampler) {
        scene.sampler.reset(m_rhi->newSampler(
                QRhiSampler::Linear, // mag filter
                QRhiSampler::Linear, // min filter
                QRhiSampler::Linear, // mipmap filter (trilinear)
                QRhiSampler::ClampToEdge,
                QRhiSampler::ClampToEdge));
        scene.sampler->create();
    }

    // Create instance buffer for per-draw instance data
    if (!scene.instanceBuffer) {
        // Allocate buffer for per-instance data (model matrix + shading + opacity + flipFlag)
        // mat4 (16 floats) + vec4 (4 floats) + float (opacity) + float (flipFlag) = 22 floats
        scene.instanceBuffer.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, 22 * sizeof(float)));
        scene.instanceBuffer->create();
    }

    // Determine how many items we'll have (either already populated or pending lazy population)
    const int itemCount = (lazyPopulateObjects != -1) ? lazyPopulateObjects : numObjects;

    // Create uniform buffer sized for the actual content
    // Each item needs up to 3 draw slots: cover + reflection + mark
    // If no items yet, we'll create the buffer later in ensureUniformBufferCapacity()
    if (!scene.uniformBuffer && itemCount > 0) {
        const int requiredSlots = itemCount * 3;
        const int totalSize = requiredSlots * scene.alignedUniformSize;
        scene.uniformBuffer.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, totalSize));
        if (scene.uniformBuffer->create()) {
            scene.uniformBufferCapacity = requiredSlots;
        } else {
            qWarning() << "YACReaderFlow3D: Failed to create uniform buffer for" << itemCount << "items";
            scene.uniformBuffer.reset();
            scene.uniformBufferCapacity = 0;
        }
    }

    // Create shader bindings for pipeline (requires uniform buffer)
    if (!scene.shaderBindings && scene.uniformBuffer) {
        scene.shaderBindings.reset(m_rhi->newShaderResourceBindings());
        scene.shaderBindings->setBindings({ QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, scene.uniformBuffer.get(), sizeof(UniformData)),
                                            QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, scene.defaultTexture.get(), scene.sampler.get()) });
        scene.shaderBindings->create();
    }

    // Create pipeline if we have all prerequisites
    ensurePipeline();

    // Submit any pending resource updates
    if (scene.resourceUpdates) {
        cb->resourceUpdate(scene.resourceUpdates);
        scene.resourceUpdates = nullptr;
    }

    // Call populate only once per data loaded.
    if (!hasBeenInitialized && lazyPopulateObjects != -1) {
        populate(lazyPopulateObjects);
        lazyPopulateObjects = -1;
    }

    hasBeenInitialized = true;
}

void YACReaderFlow3D::ensureUniformBufferCapacity(int requiredSlots)
{
    if (!m_rhi || scene.alignedUniformSize == 0)
        return;

    // Check if we need to resize
    if (scene.uniformBufferCapacity >= requiredSlots && scene.uniformBuffer)
        return;

    // Reset uniform buffer
    scene.uniformBuffer.reset();

    // Create new larger buffer
    // Each draw needs its own uniform slot (cover + reflection + optional mark = 3 per object)
    const int totalSize = requiredSlots * scene.alignedUniformSize;
    scene.uniformBuffer.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, totalSize));
    if (scene.uniformBuffer->create()) {
        scene.uniformBufferCapacity = requiredSlots;

        // Invalidate shader bindings cache since the uniform buffer changed
        qDeleteAll(scene.shaderBindingsCache);
        scene.shaderBindingsCache.clear();

        // Recreate default shader bindings for pipeline (using dynamic offset)
        scene.shaderBindings.reset(m_rhi->newShaderResourceBindings());
        scene.shaderBindings->setBindings({ QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, scene.uniformBuffer.get(), sizeof(UniformData)),
                                            QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, scene.defaultTexture.get(), scene.sampler.get()) });
        scene.shaderBindings->create();

        // If pipeline doesn't exist yet (content added after initial empty initialization),
        // we need to create it now. This is handled by ensurePipeline().
    } else {
        qWarning() << "YACReaderFlow3D: Failed to create uniform buffer of size" << totalSize;
        scene.uniformBufferCapacity = 0;
    }
}

void YACReaderFlow3D::ensurePipeline()
{
    if (scene.pipeline || !m_rhi || !scene.uniformBuffer || !scene.shaderBindings)
        return;

    // Load shaders
    QShader vertShader = getShader(QLatin1String(":/shaders/flow.vert.qsb"));
    QShader fragShader = getShader(QLatin1String(":/shaders/flow.frag.qsb"));

    if (!vertShader.isValid() || !fragShader.isValid()) {
        qWarning() << "YACReaderFlow3D: Failed to load shaders!";
        return;
    }

    // Create pipeline
    scene.pipeline.reset(m_rhi->newGraphicsPipeline());

    // Setup alpha blending
    QRhiGraphicsPipeline::TargetBlend blend;
    blend.enable = true;
    blend.srcColor = QRhiGraphicsPipeline::SrcAlpha;
    blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    blend.srcAlpha = QRhiGraphicsPipeline::One;
    blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    scene.pipeline->setTargetBlends({ blend });

    // Enable depth test
    scene.pipeline->setDepthTest(true);
    scene.pipeline->setDepthWrite(true);
    scene.pipeline->setDepthOp(QRhiGraphicsPipeline::Less);

    scene.pipeline->setCullMode(QRhiGraphicsPipeline::Back);

    // Determine the MSAA sample count to use
    int requestedSamples = renderSampleCount();
    if (requestedSamples > 1 && m_rhi) {
        QVector<int> supported = m_rhi->supportedSampleCounts();
        auto it = std::upper_bound(supported.begin(), supported.end(), requestedSamples);
        int samplesToUse = (it != supported.begin()) ? *std::prev(it) : 1;
        if (samplesToUse > 1)
            scene.pipeline->setSampleCount(samplesToUse);
    }

    // Set shaders
    scene.pipeline->setShaderStages({ { QRhiShaderStage::Vertex, vertShader },
                                      { QRhiShaderStage::Fragment, fragShader } });

    // Setup vertex input layout
    QRhiVertexInputLayout inputLayout;
    inputLayout.setBindings({
            { 5 * sizeof(float) }, // Per-vertex data (position + texCoord)
            { 22 * sizeof(float), QRhiVertexInputBinding::PerInstance } // Per-instance data
    });
    inputLayout.setAttributes({
            // Per-vertex attributes
            { 0, 0, QRhiVertexInputAttribute::Float3, 0 }, // position
            { 0, 1, QRhiVertexInputAttribute::Float2, 3 * sizeof(float) }, // texCoord

            // Per-instance attributes (model matrix as 4 vec4s)
            { 1, 2, QRhiVertexInputAttribute::Float4, 0 * sizeof(float) }, // row 0
            { 1, 3, QRhiVertexInputAttribute::Float4, 4 * sizeof(float) }, // row 1
            { 1, 4, QRhiVertexInputAttribute::Float4, 8 * sizeof(float) }, // row 2
            { 1, 5, QRhiVertexInputAttribute::Float4, 12 * sizeof(float) }, // row 3
            { 1, 6, QRhiVertexInputAttribute::Float4, 16 * sizeof(float) }, // shading vec4
            { 1, 7, QRhiVertexInputAttribute::Float, 20 * sizeof(float) }, // opacity
            { 1, 8, QRhiVertexInputAttribute::Float, 21 * sizeof(float) }, // flipFlag (1.0 = reflection)
            // rotation removed
    });
    scene.pipeline->setVertexInputLayout(inputLayout);

    // Set shader resource bindings and render pass descriptor
    scene.pipeline->setShaderResourceBindings(scene.shaderBindings.get());
    scene.pipeline->setRenderPassDescriptor(currentRenderTarget()->renderPassDescriptor());

    if (!scene.pipeline->create()) {
        qWarning() << "YACReaderFlow3D: Failed to create graphics pipeline!";
        scene.pipeline.reset();
    }
}

void YACReaderFlow3D::renderScene(QRhiCommandBuffer *cb)
{
    if (!m_rhi)
        return;

    QRhiResourceUpdateBatch *batch = scene.resourceUpdates;
    scene.resourceUpdates = nullptr;

    auto ensureBatch = [this, &batch]() {
        if (!batch)
            batch = m_rhi->nextResourceUpdateBatch();
        return batch;
    };
    auto deferBatch = [this, &batch]() {
        if (batch)
            scene.resourceUpdates = batch;
    };

#ifdef YACREADER_LIBRARY
    if (ribbonTexturesDirty || (!readRibbonImage.isNull() && !scene.markTexture) || (!readingRibbonImage.isNull() && !scene.readingTexture))
        syncRibbonTextures(ensureBatch());
#endif

    const QSize outputSize = currentRenderTarget()->pixelSize();
    const QColor clearColor = backgroundColor;

    // Every swap chain frame needs a pass that clears it: the back buffer content is undefined.
    // Pending uploads (e.g. recreated ribbon textures) also have to reach the GPU.
    if (numObjects == 0) {
        cb->beginPass(currentRenderTarget(), clearColor, { 1.0f, 0 }, batch);
        cb->endPass();
        // Nothing to animate. Expose, resize and data changes request the next frame.
        stopAnimationTimer();
        return;
    }

    // Update positions and animations
    updatePositions();

    // Update index label if values changed
    updateIndexLabel();

    // Prepare view-projection matrix
    // Use fixed 20.0 degrees FOV - zoom is controlled via cfZ (camera distance)
    QMatrix4x4 projectionMatrix;
    projectionMatrix.perspective(20.0, float(outputSize.width()) / float(outputSize.height()), 1.0, 200.0);

    QMatrix4x4 viewMatrix;
    viewMatrix.translate(config.cfX, config.cfY, config.cfZ);
    viewMatrix.rotate(config.cfRX, 1, 0, 0);
    viewMatrix.rotate(viewRotate * config.viewAngle + config.cfRY, 0, 1, 0);
    viewMatrix.rotate(config.cfRZ, 0, 0, 1);

    QMatrix4x4 viewProjectionMatrix = projectionMatrix * viewMatrix;

    // Build draw order (back to front for proper alpha blending)
    QVector<int> drawOrder;
    for (int count = numObjects - 1; count > -1; count--) {
        if (count > currentSelected) {
            drawOrder.append(count);
        }
    }
    for (int count = 0; count < numObjects - 1; count++) {
        if (count < currentSelected) {
            drawOrder.append(count);
        }
    }
    drawOrder.append(currentSelected);

    // Structure to hold draw info
    struct DrawInfo {
        int imageIndex;
        bool isReflection;
        bool isMark;
        QRhiTexture *texture;
        float instanceData[22];
        UniformData uniformData;
    };

    auto isVisibleInNDC = [&](const YACReader3DImageRHI &image, bool isReflection, bool isMark) {
        QMatrix4x4 modelMatrix;
        modelMatrix.translate(image.current.x, image.current.y, image.current.z);
        modelMatrix.rotate(image.current.rot, 0, 1, 0);

        if (isMark) {
            float markWidth = 0.15f;
            float markHeight = 0.2f;
            float markCenterX = image.width / 2.0f - 0.125f;
            float markCenterY = -0.588f + image.height;
            modelMatrix.translate(markCenterX, markCenterY, 0.001f);
            modelMatrix.scale(markWidth, markHeight, 1.0f);
        } else {
            if (isReflection) {
                modelMatrix.translate(0.0f, -0.5f - image.height / 2.0f, 0.0f);
            } else {
                modelMatrix.translate(0.0f, -0.5f + image.height / 2.0f, 0.0f);
            }
            modelMatrix.scale(image.width, image.height, 1.0f);
        }

        QVector4D center = modelMatrix * QVector4D(0, 0, 0, 1);
        QVector4D clip = viewProjectionMatrix * center;
        if (clip.w() == 0.0f)
            return true; // be conservative

        // Project a world-space edge to estimate a projected radius in NDC.
        // Use the modelMatrix's X axis (includes rotation+scale) as direction,
        // normalize it and multiply by cached boundingRadius (world units).
        QVector4D rightV = modelMatrix * QVector4D(1, 0, 0, 0); // direction (w=0)
        QVector3D right3(rightV.x(), rightV.y(), rightV.z());
        float len = right3.length();
        if (len == 0.0f)
            return true; // conservative
        right3 /= len;

        float worldRadius = image.boundingRadius;
        if (isMark) {
            float markWidth = 0.15f;
            float markHeight = 0.2f;
            worldRadius = 0.5f * std::sqrt(markWidth * markWidth + markHeight * markHeight);
        }

        QVector4D edgeWorld = center + QVector4D(right3 * worldRadius, 0.0f);
        QVector4D edgeClip = viewProjectionMatrix * edgeWorld;
        if (edgeClip.w() == 0.0f)
            return true;

        QVector2D nc(clip.x() / clip.w(), clip.y() / clip.w());
        QVector2D ne(edgeClip.x() / edgeClip.w(), edgeClip.y() / edgeClip.w());
        float projectedRadius = (ne - nc).length();

        const float margin = isMark ? 0.6f : 1.2f;
        if (nc.x() + projectedRadius < -1.0f - margin || nc.x() - projectedRadius > 1.0f + margin ||
            nc.y() + projectedRadius < -1.0f - margin || nc.y() - projectedRadius > 1.0f + margin)
            return false;
        return true;
    };

    // Collect all draws we need to make
    QVector<DrawInfo> draws;

    // Start timing for this render call (measures CPU time spent in this function)
#if defined(YACREADER_RHI_PERF)
    QElapsedTimer perfTimer;
    perfTimer.start();
#endif

    // Phase 1: Add all reflections
    for (int idx : drawOrder) {
        if (idx < 0 || idx >= images.size() || !images[idx].texture)
            continue;

        // Painted in the plain background color, so it would not be visible
        if (coverOpacity(images[idx]) <= 0.0f)
            continue;

        if (!isVisibleInNDC(images[idx], true, false))
            continue;

        DrawInfo reflDraw;
        reflDraw.imageIndex = idx;
        reflDraw.isReflection = true;
        reflDraw.isMark = false;
        reflDraw.texture = images[idx].texture;

        prepareDrawData(images[idx], true, false, viewProjectionMatrix, reflDraw.instanceData, reflDraw.uniformData);
        draws.append(reflDraw);
    }

    // Phase 2: Add all covers (and marks)
    for (int idx : drawOrder) {
        if (idx < 0 || idx >= images.size() || !images[idx].texture)
            continue;

        // Painted in the plain background color, so it would not be visible
        if (coverOpacity(images[idx]) <= 0.0f)
            continue;

        if (!isVisibleInNDC(images[idx], false, false)) {
            continue;
        }

        DrawInfo coverDraw;
        coverDraw.imageIndex = idx;
        coverDraw.isReflection = false;
        coverDraw.isMark = false;
        coverDraw.texture = images[idx].texture;
        prepareDrawData(images[idx], false, false, viewProjectionMatrix, coverDraw.instanceData, coverDraw.uniformData);
        draws.append(coverDraw);

        if (idx < 0 || idx >= marks.size())
            continue;

        if (idx >= loaded.size())
            continue;

        // Add mark draw immediately after its cover
        if (showMarks && loaded[idx] && marks[idx] != YACReader::Unread) {
            QRhiTexture *markTex = (marks[idx] == YACReader::Read) ? scene.markTexture.get() : scene.readingTexture.get();
            if (markTex) {
                if (!isVisibleInNDC(images[idx], false, true))
                    continue;
                DrawInfo markDraw;
                markDraw.imageIndex = idx;
                markDraw.isReflection = false;
                markDraw.isMark = true;
                markDraw.texture = markTex;
                prepareDrawData(images[idx], false, true, viewProjectionMatrix, markDraw.instanceData, markDraw.uniformData);
                draws.append(markDraw);
            }
        }
    }

    // Index label, drawn last in window pixel coordinates over the covers
    syncOverlayTexture(ensureBatch());
    if (scene.overlayTexture) {
        const QSize overlaySize = scene.overlayTexture->pixelSize();
        const float margin = std::round(10.0f * devicePixelRatio());
        // Nearest depth, so the covers never hide the label
        const float overlayZ = m_rhi->isClipDepthZeroToOne() ? 0.0f : 0.999f;

        QMatrix4x4 overlayProjection;
        overlayProjection.ortho(0, outputSize.width(), 0, outputSize.height(), -1, 1);

        QMatrix4x4 overlayModel;
        overlayModel.translate(margin + overlaySize.width() / 2.0f,
                               outputSize.height() - margin - overlaySize.height() / 2.0f,
                               overlayZ);
        overlayModel.scale(overlaySize.width(), overlaySize.height(), 1.0f);

        DrawInfo overlayDraw;
        overlayDraw.imageIndex = -1;
        overlayDraw.isReflection = false;
        overlayDraw.isMark = false;
        overlayDraw.texture = scene.overlayTexture.get();

        const float *modelData = overlayModel.constData();
        for (int i = 0; i < 16; ++i)
            overlayDraw.instanceData[i] = modelData[i];
        for (int i = 16; i < 21; ++i)
            overlayDraw.instanceData[i] = 1.0f; // no shading, full opacity
        overlayDraw.instanceData[21] = 0.0f; // not a reflection

        const float *projectionData = overlayProjection.constData();
        for (int i = 0; i < 16; ++i)
            overlayDraw.uniformData.viewProjectionMatrix[i] = projectionData[i];
        overlayDraw.uniformData.backgroundColor[0] = backgroundColor.redF();
        overlayDraw.uniformData.backgroundColor[1] = backgroundColor.greenF();
        overlayDraw.uniformData.backgroundColor[2] = backgroundColor.blueF();
        overlayDraw.uniformData._pad0 = 0.0f;
        overlayDraw.uniformData.reflectionUp = reflectionUp;
        overlayDraw.uniformData.reflectionDown = reflectionBottom;
        overlayDraw.uniformData.isReflection = 0.0f;
        overlayDraw.uniformData._pad1 = 0.0f;

        draws.append(overlayDraw);
    }

    // Ensure uniform buffer is large enough
    ensureUniformBufferCapacity(draws.size());

    if (!scene.uniformBuffer) {
        deferBatch();
        qWarning() << "YACReaderFlow3D: No uniform buffer available for rendering";
        return;
    }

    // Ensure pipeline exists (may not exist if content was added after empty initialization)
    ensurePipeline();

    if (!scene.pipeline) {
        deferBatch();
        qWarning() << "YACReaderFlow3D: No pipeline available for rendering";
        return;
    }

    // Ensure instance buffer is large enough for all draws
    auto requiredInstanceSize = static_cast<quint32>(draws.size() * 22 * sizeof(float));
    if (!scene.instanceBuffer || scene.instanceBuffer->size() < requiredInstanceSize) {
        scene.instanceBuffer.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, requiredInstanceSize));
        if (!scene.instanceBuffer->create()) {
            deferBatch();
            qWarning() << "YACReaderFlow3D: Failed to create instance buffer of size" << requiredInstanceSize;
            return;
        }
    }

    // === PHASE 1: PREPARE (BEFORE PASS) ===
    // Update ALL uniform and instance data for ALL draws in one batch
    batch = ensureBatch();

    // Process pending texture uploads
    if (!pendingTextureUploads.isEmpty()) {
        for (const auto &upload : std::as_const(pendingTextureUploads)) {
            if (upload.index >= 0 && upload.index < images.size() && images[upload.index].texture) {
                batch->uploadTexture(images[upload.index].texture, upload.image);
                batch->generateMips(images[upload.index].texture);
            }
        }
        pendingTextureUploads.clear();
    }

    // Update uniform buffer with all draw data
    for (int i = 0; i < draws.size(); ++i) {
        int offset = i * scene.alignedUniformSize;
        batch->updateDynamicBuffer(scene.uniformBuffer.get(), offset, sizeof(UniformData), &draws[i].uniformData);
    }

    // Update instance buffer with all instance data
    for (int i = 0; i < draws.size(); ++i) {
        int offset = i * 22 * sizeof(float);
        batch->updateDynamicBuffer(scene.instanceBuffer.get(), offset, 22 * sizeof(float), draws[i].instanceData);
    }

    // === PHASE 2: RENDER (DURING PASS) ===
    cb->beginPass(currentRenderTarget(), clearColor, { 1.0f, 0 }, batch);
    batch = nullptr;

    cb->setGraphicsPipeline(scene.pipeline.get());
    cb->setViewport(QRhiViewport(0, 0, outputSize.width(), outputSize.height()));

    // Execute all draws
    for (int i = 0; i < draws.size(); ++i) {
        const DrawInfo &draw = draws[i];
        executeDrawWithOffset(cb, draw.texture, draw.instanceData, i);
    }

    cb->endPass();

    // Measure elapsed CPU time for render and update perf label periodically
#if defined(YACREADER_RHI_PERF)
    qint64 ns = perfTimer.nsecsElapsed();
    double ms = double(ns) / 1e6;

    perfAccumMs += ms;
    perfAccumCount += 1;
    perfFrameCounter += 1;

    if (perfFrameCounter >= perfUpdateEvery) {
        // compute average
        if (perfAccumCount > 0)
            lastRenderMs = perfAccumMs / perfAccumCount;

        // reset accumulators
        perfAccumMs = 0.0;
        perfAccumCount = 0;
        perfFrameCounter = 0;

        // Shown in the index label from the next frame on
        overlayTextureDirty = true;
    }
#endif
}

float YACReaderFlow3D::coverOpacity(const YACReader3DImageRHI &image) const
{
    return 1 - 1 / (config.animationFadeOutDist + config.viewRotateLightStrenght * fabs(viewRotate)) * fabs(0 - image.current.x);
}

void YACReaderFlow3D::prepareDrawData(const YACReader3DImageRHI &image, bool isReflection, bool isMark,
                                      const QMatrix4x4 &viewProjectionMatrix,
                                      float *outInstanceData, UniformData &outUniformData)
{
    float w = image.width;
    float h = image.height;

    // Calculate opacity
    float opacity = coverOpacity(image);

    // Calculate shading
    float LShading = ((config.rotation != 0) ? ((image.current.rot < 0) ? 1 - 1 / config.rotation * image.current.rot : 1) : 1);
    float RShading = ((config.rotation != 0) ? ((image.current.rot > 0) ? 1 - 1 / (config.rotation * -1) * image.current.rot : 1) : 1);
    float LUP = shadingTop + (1 - shadingTop) * LShading;
    float LDOWN = shadingBottom + (1 - shadingBottom) * LShading;
    float RUP = shadingTop + (1 - shadingTop) * RShading;
    float RDOWN = shadingBottom + (1 - shadingBottom) * RShading;

    QMatrix4x4 modelMatrix;
    modelMatrix.translate(image.current.x, image.current.y, image.current.z);
    modelMatrix.rotate(image.current.rot, 0, 1, 0);

    if (isMark) {
        // Mark-specific transform
        float markWidth = 0.15f;
        float markHeight = 0.2f;
        float markCenterX = w / 2.0f - 0.125f;
        float markCenterY = -0.588f + h;
        modelMatrix.translate(markCenterX, markCenterY, 0.001f);
        modelMatrix.scale(markWidth, markHeight, 1.0f);

        float shadingValue = RUP * opacity;
        outInstanceData[16] = shadingValue;
        outInstanceData[17] = shadingValue;
        outInstanceData[18] = shadingValue;
        outInstanceData[19] = shadingValue;
        outInstanceData[20] = 1.0f;
        outInstanceData[21] = isReflection ? 1.0f : 0.0f;
    } else {
        // Cover/reflection transform
        if (isReflection) {
            modelMatrix.translate(0.0f, -0.5f - h / 2.0f, 0.0f);
            // Swap vertical shading for reflection
            float temp = LUP;
            LUP = LDOWN;
            LDOWN = temp;
            temp = RUP;
            RUP = RDOWN;
            RDOWN = temp;
        } else {
            modelMatrix.translate(0.0f, -0.5f + h / 2.0f, 0.0f);
        }
        modelMatrix.scale(w, h, 1.0f);

        outInstanceData[16] = LUP;
        outInstanceData[17] = LDOWN;
        outInstanceData[18] = RUP;
        outInstanceData[19] = RDOWN;
        outInstanceData[20] = opacity;
        outInstanceData[21] = isReflection ? 1.0f : 0.0f;
    }

    // Pack model matrix into instance data
    const float *matData = modelMatrix.constData();
    for (int i = 0; i < 16; i++) {
        outInstanceData[i] = matData[i];
    }

    // Prepare uniform data (copy float data into POD arrays)
    const float *vp = viewProjectionMatrix.constData();
    for (int m = 0; m < 16; ++m)
        outUniformData.viewProjectionMatrix[m] = vp[m];

    outUniformData.backgroundColor[0] = backgroundColor.redF();
    outUniformData.backgroundColor[1] = backgroundColor.greenF();
    outUniformData.backgroundColor[2] = backgroundColor.blueF();
    outUniformData._pad0 = 0.0f;

    outUniformData.reflectionUp = reflectionUp;
    outUniformData.reflectionDown = reflectionBottom;
    outUniformData.isReflection = isReflection ? 1.0f : 0.0f;
    outUniformData._pad1 = 0.0f;
}

void YACReaderFlow3D::executeDrawWithOffset(QRhiCommandBuffer *cb, QRhiTexture *texture,
                                            const float *instanceData, int uniformSlot)
{
    if (!texture || !scene.instanceBuffer || !scene.vertexBuffer)
        return;

    Q_UNUSED(instanceData)

    // Get or create shader resource bindings for this texture with dynamic offset support
    QRhiShaderResourceBindings *srb = scene.shaderBindingsCache.value(texture, nullptr);
    if (!srb) {
        srb = m_rhi->newShaderResourceBindings();
        srb->setBindings({ QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, scene.uniformBuffer.get(), sizeof(UniformData)),
                           QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, texture, scene.sampler.get()) });
        srb->create();
        scene.shaderBindingsCache.insert(texture, srb);
    }

    // Set shader resources with dynamic offset for uniform buffer
    QRhiCommandBuffer::DynamicOffset dynOfs[] = {
        { 0, quint32(uniformSlot * scene.alignedUniformSize) }
    };
    cb->setShaderResources(srb, 1, dynOfs);

    // Bind vertex buffers with offset into instance buffer
    const QRhiCommandBuffer::VertexInput vbufBindings[] = {
        { scene.vertexBuffer.get(), 0 },
        { scene.instanceBuffer.get(), quint32(uniformSlot * 22 * sizeof(float)) }
    };
    cb->setVertexInput(0, 2, vbufBindings);

    // Draw two triangles (6 vertices) forming a quad
    cb->draw(6);
}

void YACReaderFlow3D::removeCachedShaderBindings(QRhiTexture *texture)
{
    if (!texture)
        return;

    auto it = scene.shaderBindingsCache.find(texture);
    if (it != scene.shaderBindingsCache.end()) {
        delete it.value();
        scene.shaderBindingsCache.erase(it);
    }
}

void YACReaderFlow3D::syncRibbonTextures(QRhiResourceUpdateBatch *batch)
{
#ifndef YACREADER_LIBRARY
    Q_UNUSED(batch);
    ribbonTexturesDirty = false;
#else
    if (!m_rhi || !batch)
        return;

    bool allTexturesReady = true;

    auto syncTexture = [this, batch, &allTexturesReady](std::unique_ptr<QRhiTexture> &texture, const QImage &image, const char *name) {
        if (image.isNull()) {
            if (texture) {
                removeCachedShaderBindings(texture.get());
                texture.reset();
            }
            return;
        }

        if (texture && !ribbonTexturesDirty)
            return;

        if (texture) {
            removeCachedShaderBindings(texture.get());
            texture.reset();
        }

        std::unique_ptr<QRhiTexture> newTexture(m_rhi->newTexture(QRhiTexture::RGBA8, image.size(), 1, QRhiTexture::MipMapped | QRhiTexture::UsedWithGenerateMips));
        if (!newTexture->create()) {
            qWarning() << "YACReaderFlow3D: Failed to create" << name << "ribbon texture";
            allTexturesReady = false;
            return;
        }

        batch->uploadTexture(newTexture.get(), image);
        batch->generateMips(newTexture.get());
        texture = std::move(newTexture);
    };

    syncTexture(scene.markTexture, readRibbonImage, "read");
    syncTexture(scene.readingTexture, readingRibbonImage, "reading");

    ribbonTexturesDirty = !allTexturesReady;
#endif
}

void YACReaderFlow3D::resizeEvent(QResizeEvent *event)
{
    QWindow::resizeEvent(event);
    updateIndexLabelStyle();
    requestRender();
}

void YACReaderFlow3D::requestRender()
{
    requestUpdate();
}

QRhiRenderTarget *YACReaderFlow3D::currentRenderTarget() const
{
    return swapChain ? swapChain->currentFrameRenderTarget() : nullptr;
}

int YACReaderFlow3D::renderSampleCount() const
{
    return swapChain ? swapChain->sampleCount() : 1;
}

bool YACReaderFlow3D::initializeRhi()
{
    QRhi::Implementation implementation;
#if defined(Q_OS_WIN)
    implementation = QRhi::D3D11;
    QRhiD3D11InitParams params;
    ownedRhi.reset(QRhi::create(implementation, &params));
#elif defined(Q_OS_MACOS)
    implementation = QRhi::Metal;
    QRhiMetalInitParams params;
    ownedRhi.reset(QRhi::create(implementation, &params));
#else
    implementation = QRhi::OpenGLES2;
    fallbackSurface.reset(QRhiGles2InitParams::newFallbackSurface(format()));
    QRhiGles2InitParams params;
    params.format = format();
    params.fallbackSurface = fallbackSurface.get();
    params.window = this;
    ownedRhi.reset(QRhi::create(implementation, &params));
#endif
    Q_UNUSED(implementation);
    if (!ownedRhi)
        return false;

    m_rhi = ownedRhi.get();
    swapChain.reset(m_rhi->newSwapChain());
    swapChain->setWindow(this);

    int samples = 1;
    const auto supportedSamples = m_rhi->supportedSampleCounts();
    for (int supported : supportedSamples) {
        if (supported <= 4)
            samples = qMax(samples, supported);
    }
    swapChain->setSampleCount(samples);
    depthStencil.reset(m_rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, QSize(), samples, QRhiRenderBuffer::UsedWithSwapChainOnly));
    swapChain->setDepthStencil(depthStencil.get());
    renderPassDescriptor.reset(swapChain->newCompatibleRenderPassDescriptor());
    swapChain->setRenderPassDescriptor(renderPassDescriptor.get());
    newlyExposed = true;
    return true;
}

void YACReaderFlow3D::releaseSwapChain()
{
    swapChainReady = false;
    swapChain.reset();
    depthStencil.reset();
    renderPassDescriptor.reset();
}

void YACReaderFlow3D::releaseRhi()
{
    stopAnimationTimer();
    QRhiTexture *defaultTexture = scene.defaultTexture.get();
    for (auto &image : images) {
        if (image.texture && image.texture != defaultTexture)
            delete image.texture;
        image.texture = nullptr;
    }
    loaded.fill(false);
    pendingTextureUploads.clear();
    scene.reset();
    overlayTextureDirty = true;
    releaseSwapChain();
    m_rhi = nullptr;
    ownedRhi.reset();
    fallbackSurface.reset();
    hasBeenInitialized = false;
}

void YACReaderFlow3D::renderFrame()
{
    // Expose events can arrive while a frame is recorded (e.g. during a swap chain resize)
    if (renderingFrame || !isExposed() || size().isEmpty())
        return;
    const QScopedValueRollback<bool> renderingFrameGuard(renderingFrame, true);

    if (!m_rhi && !initializeRhi()) {
        // Try again on the next expose or data change, not on every timer tick
        stopAnimationTimer();
        if (!rhiInitializationFailed)
            qWarning() << "YACReaderFlow3D: Failed to initialize QRhi";
        rhiInitializationFailed = true;
        return;
    }
    rhiInitializationFailed = false;

    if (swapChain->currentPixelSize() != swapChain->surfacePixelSize() || newlyExposed) {
        swapChainReady = swapChain->createOrResize();
        newlyExposed = false;
    }
    if (!swapChainReady) {
        recoverFromDeviceLoss();
        return;
    }

    QRhi::FrameOpResult result = m_rhi->beginFrame(swapChain.get());
    if (result == QRhi::FrameOpSwapChainOutOfDate) {
        swapChainReady = swapChain->createOrResize();
        if (!swapChainReady) {
            recoverFromDeviceLoss();
            return;
        }
        result = m_rhi->beginFrame(swapChain.get());
    }
    if (result != QRhi::FrameOpSuccess) {
        recoverFromDeviceLoss();
        return;
    }

    QRhiCommandBuffer *cb = swapChain->currentFrameCommandBuffer();
    initializeScene(cb);
    renderScene(cb);
    // Device loss is most often detected when the frame is presented
    if (m_rhi->endFrame(swapChain.get()) != QRhi::FrameOpSuccess)
        recoverFromDeviceLoss();
}

void YACReaderFlow3D::recoverFromDeviceLoss()
{
    // Not every backend reports a lost device with FrameOpDeviceLost from every call (D3D11
    // detects it in Present() and later frames only fail), so ask the QRhi directly.
    if (!m_rhi || !m_rhi->isDeviceLost())
        return;
    qWarning() << "YACReaderFlow3D: Graphics device lost, recreating the renderer";
    releaseRhi();
    requestUpdate();
}

void YACReaderFlow3D::exposeEvent(QExposeEvent *event)
{
    QWindow::exposeEvent(event);
    if (isExposed()) {
        newlyExposed = true;
        startAnimationTimer();
        // Render now (like the QRhiWidget flow did on every repaint), so a newly shown or
        // resized window never shows undefined swap chain content until the next timer tick.
        renderFrame();
    } else
        stopAnimationTimer();
}

bool YACReaderFlow3D::event(QEvent *event)
{
    if (event->type() == QEvent::UpdateRequest) {
        renderFrame();
        return true;
    }
    if (event->type() == QEvent::PlatformSurface) {
        auto *surfaceEvent = static_cast<QPlatformSurfaceEvent *>(event);
        if (surfaceEvent->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
            releaseRhi();
    }
    if (event->type() == QEvent::DevicePixelRatioChange) {
        updateIndexLabelStyle();
        requestRender();
    }
    return QWindow::event(event);
}

QString YACReaderFlow3D::rhiBackendName() const
{
    if (!m_rhi) {
#if defined(Q_OS_WIN)
        return rhiBackendDisplayName(QRhi::D3D11);
#elif defined(Q_OS_MACOS)
        return rhiBackendDisplayName(QRhi::Metal);
#else
        return rhiBackendDisplayName(QRhi::OpenGLES2);
#endif
    }
    return rhiBackendDisplayName(m_rhi->backend());
}

QString YACReaderFlow3D::rhiDeviceName() const
{
    return m_rhi ? QString::fromUtf8(m_rhi->driverInfo().deviceName) : QString();
}

// Empty when the backend does not report it (D3D11/D3D12 and OpenGL only flag software adapters)
QString YACReaderFlow3D::rhiDeviceType() const
{
    if (!m_rhi)
        return QString();

    switch (m_rhi->driverInfo().deviceType) {
    case QRhiDriverInfo::UnknownDevice:
        return QString();
    case QRhiDriverInfo::IntegratedDevice:
        return QStringLiteral("Integrated");
    case QRhiDriverInfo::DiscreteDevice:
        return QStringLiteral("Discrete");
    case QRhiDriverInfo::ExternalDevice:
        return QStringLiteral("External");
    case QRhiDriverInfo::VirtualDevice:
        return QStringLiteral("Virtual");
    case QRhiDriverInfo::CpuDevice:
        return QStringLiteral("CPU (software)");
    }
    return QStringLiteral("Unknown");
}

void YACReaderFlow3D::cleanupAnimation()
{
    config.animationStep = stepBackup;
    viewRotateActive = 0;
}

void YACReaderFlow3D::draw()
{
    requestRender();
}

void YACReaderFlow3D::calcPos(YACReader3DImageRHI &image, int pos)
{
    if (flowRightToLeft) {
        pos = pos * -1;
    }

    if (pos == 0) {
        image.current = centerPos;
    } else {
        if (pos > 0) {
            image.current.x = (config.centerDistance) + (config.xDistance * pos);
            image.current.y = config.yDistance * pos * -1;
            image.current.z = config.zDistance * pos * -1;
            image.current.rot = config.rotation;
        } else {
            image.current.x = (config.centerDistance) * -1 + (config.xDistance * pos);
            image.current.y = config.yDistance * pos;
            image.current.z = config.zDistance * pos;
            image.current.rot = config.rotation * -1;
        }
    }
}

void YACReaderFlow3D::calcVector(YACReader3DVector &vector, int pos)
{
    calcPos(dummy, pos);
    vector.x = dummy.current.x;
    vector.y = dummy.current.y;
    vector.z = dummy.current.z;
    vector.rot = dummy.current.rot;
}

bool YACReaderFlow3D::animate(YACReader3DVector &currentVector, YACReader3DVector &toVector, float step, float rotationStep)
{
    float rotDiff = toVector.rot - currentVector.rot;
    float xDiff = toVector.x - currentVector.x;
    float yDiff = toVector.y - currentVector.y;
    float zDiff = toVector.z - currentVector.z;

    if (fabs(rotDiff) < 0.01 && fabs(xDiff) < 0.001 && fabs(yDiff) < 0.001 && fabs(zDiff) < 0.001)
        return true;

    currentVector.x = currentVector.x + xDiff * step;
    currentVector.y = currentVector.y + yDiff * step;
    currentVector.z = currentVector.z + zDiff * step;

    if (fabs(rotDiff) > 0.01) {
        currentVector.rot = currentVector.rot + rotDiff * rotationStep;
    } else {
        viewRotateActive = 0;
    }

    return false;
}

void YACReaderFlow3D::showPrevious()
{
    startAnimationTimer();

    if (currentSelected > 0) {
        currentSelected--;
        emit centerIndexChanged(currentSelected);
        config.animationStep *= config.animationSpeedUp;

        if (config.animationStep > config.animationStepMax) {
            config.animationStep = config.animationStepMax;
        }

        if (viewRotateActive && viewRotate > -1) {
            viewRotate -= config.viewRotateAdd;
        }

        viewRotateActive = 1;
    }
}

void YACReaderFlow3D::showNext()
{
    startAnimationTimer();

    if (currentSelected < numObjects - 1) {
        currentSelected++;
        emit centerIndexChanged(currentSelected);
        config.animationStep *= config.animationSpeedUp;

        if (config.animationStep > config.animationStepMax) {
            config.animationStep = config.animationStepMax;
        }

        if (viewRotateActive && viewRotate < 1) {
            viewRotate += config.viewRotateAdd;
        }

        viewRotateActive = 1;
    }
}

void YACReaderFlow3D::setCurrentIndex(int pos)
{
    if (!(pos >= 0 && pos < images.length() && images.length() > 0))
        return;
    if (pos >= images.length() && images.length() > 0)
        pos = images.length() - 1;

    startAnimationTimer();

    currentSelected = pos;
    config.animationStep *= config.animationSpeedUp;

    if (config.animationStep > config.animationStepMax) {
        config.animationStep = config.animationStepMax;
    }

    if (viewRotateActive && viewRotate < 1) {
        viewRotate += config.viewRotateAdd;
    }

    viewRotateActive = 1;
}

void YACReaderFlow3D::setCurrentIndexWithoutAnimation(int pos)
{
    if (pos < 0)
        return;

    if (images.isEmpty() && lazyPopulateObjects > 0) {
        pendingCurrentIndex = qMin(pos, lazyPopulateObjects - 1);
        return;
    }

    if (pos >= images.size())
        return;

    pendingCurrentIndex = -1;
    currentSelected = pos;
    for (auto index = 0; index < images.size(); ++index) {
        calcVector(images[index].animEnd, index - currentSelected);
        images[index].current = images[index].animEnd;
    }

    viewRotate = 0;
    cleanupAnimation();
    startAnimationTimer();
}

void YACReaderFlow3D::updatePositions()
{
    int count;
    bool stopAnimation = true;

    const double elapsedMs = animationClock.isValid() ? animationClock.nsecsElapsed() / 1e6 : frameInterval();
    animationClock.start();
    const double frames = std::min(elapsedMs, maxFrameMs) / presetFrameMs;
    const float step = stepForFrames(config.animationStep, frames);
    const float rotationStep = stepForFrames(config.animationStep * config.preRotation, frames);

    for (count = numObjects - 1; count > -1; count--) {
        calcVector(images[count].animEnd, count - currentSelected);
        if (!animate(images[count].current, images[count].animEnd, step, rotationStep))
            stopAnimation = false;
    }

    if (!viewRotateActive) {
        viewRotate += (0 - viewRotate) * stepForFrames(config.viewRotateSub, frames);
    }

    if (fabs(images[currentSelected].current.x - images[currentSelected].animEnd.x) < 1) {
        cleanupAnimation();
        if (updateCount >= 0) {
            updateCount = 0;
            updateImageData();
        } else
            updateCount++;
    } else
        updateCount++;

    if (stopAnimation)
        stopAnimationTimer();
}

void YACReaderFlow3D::insert(QRhiTexture *texture, float x, float y, int item)
{
    startAnimationTimer();

    if (item == -1) {
        images.push_back(YACReader3DImageRHI());
        item = numObjects;
        numObjects++;
        calcVector(images[item].current, item);
        images[item].current.z = images[item].current.z - 1;
    }

    images[item].texture = texture;
    images[item].width = x;
    images[item].height = y;
    images[item].index = item;
}

void YACReaderFlow3D::remove(int item)
{
    if (item < 0 || item >= images.size())
        return;

    startAnimationTimer();

    loaded.remove(item);
    marks.remove(item);

    if (item <= currentSelected && currentSelected != 0) {
        currentSelected--;
    }

    QRhiTexture *texture = images[item].texture;

    int count = item;
    while (count <= numObjects - 1) {
        images[count].index--;
        count++;
    }
    images.removeAt(item);

    if (texture != scene.defaultTexture.get()) {
        // Remove shader bindings for this texture before deleting it
        auto it = scene.shaderBindingsCache.find(texture);
        if (it != scene.shaderBindingsCache.end()) {
            delete it.value();
            scene.shaderBindingsCache.erase(it);
        }
        delete texture;
    }

    numObjects--;
}

void YACReaderFlow3D::add(int item)
{
    float x = 1;
    float y = 1 * (700.f / 480.0f);

    images.insert(item, YACReader3DImageRHI());
    loaded.insert(item, false);
    marks.insert(item, YACReader::Unread);
    numObjects++;

    for (int i = item + 1; i < numObjects; i++) {
        images[i].index++;
    }

    insert(scene.defaultTexture.get(), x, y, item);
}

YACReader3DImageRHI YACReaderFlow3D::getCurrentSelected()
{
    return images[currentSelected];
}

void YACReaderFlow3D::replace(QRhiTexture *texture, float x, float y, int item)
{
    startAnimationTimer();

    if (images[item].index == item) {
        images[item].texture = texture;
        images[item].width = x;
        images[item].height = y;
        loaded[item] = true;
    } else
        loaded[item] = false;
}

void YACReaderFlow3D::populate(int n)
{
    if (hasBeenInitialized) {
        clear();
    }

    float x = 1;
    float y = 1 * (700.f / 480.0f);
    int i;

    for (i = 0; i < n; i++) {
        insert(scene.defaultTexture.get(), x, y);
    }

    loaded = QVector<bool>(n, false);

    if (pendingCurrentIndex >= 0 && n > 0) {
        const auto index = qMin(pendingCurrentIndex, n - 1);
        setCurrentIndexWithoutAnimation(index);
        emit centerIndexChanged(index);
    } else {
        emit centerIndexChanged(0);
    }
}

void YACReaderFlow3D::reset()
{
    startAnimationTimer();

    currentSelected = 0;
    loaded.clear();
    marks.clear();

    // Clean up image textures and remove their entries from shader bindings cache
    for (int i = 0; i < numObjects; i++) {
        if (images[i].texture != scene.defaultTexture.get()) {
            // Remove shader bindings for this texture before deleting it
            auto it = scene.shaderBindingsCache.find(images[i].texture);
            if (it != scene.shaderBindingsCache.end()) {
                delete it.value();
                scene.shaderBindingsCache.erase(it);
            }
            delete images[i].texture;
        }
    }

    numObjects = 0;
    images.clear();
    pendingCurrentIndex = -1;

    if (!hasBeenInitialized)
        lazyPopulateObjects = -1;
}

void YACReaderFlow3D::reload()
{
    startAnimationTimer();
    int n = numObjects;
    reset();
    populate(n);
}

// Slot implementations
void YACReaderFlow3D::setCF_RX(int value)
{
    startAnimationTimer();
    config.cfRX = value;
}

void YACReaderFlow3D::setCF_RY(int value)
{
    startAnimationTimer();
    config.cfRY = value;
}

void YACReaderFlow3D::setCF_RZ(int value)
{
    startAnimationTimer();
    config.cfRZ = value;
}

void YACReaderFlow3D::setRotation(int angle)
{
    startAnimationTimer();
    config.rotation = -angle;
}

void YACReaderFlow3D::setX_Distance(int distance)
{
    startAnimationTimer();
    config.xDistance = distance / 100.0;
}

void YACReaderFlow3D::setCenter_Distance(int distance)
{
    startAnimationTimer();
    config.centerDistance = distance / 100.0;
}

void YACReaderFlow3D::setZ_Distance(int distance)
{
    startAnimationTimer();
    config.zDistance = distance / 100.0;
}

void YACReaderFlow3D::setCF_Y(int value)
{
    startAnimationTimer();
    config.cfY = value / 100.0;
}

void YACReaderFlow3D::setCF_Z(int value)
{
    startAnimationTimer();
    config.cfZ = value;
}

void YACReaderFlow3D::setY_Distance(int value)
{
    startAnimationTimer();
    config.yDistance = value / 100.0;
}

void YACReaderFlow3D::setFadeOutDist(int value)
{
    startAnimationTimer();
    config.animationFadeOutDist = value;
}

void YACReaderFlow3D::setLightStrenght(int value)
{
    startAnimationTimer();
    config.viewRotateLightStrenght = value;
}

void YACReaderFlow3D::setMaxAngle(int value)
{
    startAnimationTimer();
    config.viewAngle = value;
}

void YACReaderFlow3D::setPreset(const Preset &p)
{
    startAnimationTimer();
    config = p;
}

void YACReaderFlow3D::setZoom(int zoom)
{
    startAnimationTimer();
    config.zoom = zoom;
}

void YACReaderFlow3D::setPerformance(Performance performance)
{
    if (this->performance != performance) {
        startAnimationTimer();
        this->performance = performance;
        reload();
    }
}

void YACReaderFlow3D::useVSync(bool b)
{
    // No-op for RHI - VSync is handled by the platform
    Q_UNUSED(b);
}

void YACReaderFlow3D::setShowMarks(bool value)
{
    startAnimationTimer();
    showMarks = value;
}

void YACReaderFlow3D::setMarks(QVector<YACReader::YACReaderComicReadStatus> marks)
{
    startAnimationTimer();
    this->marks = marks;
}

void YACReaderFlow3D::setMarkImage(QImage &image)
{
    Q_UNUSED(image);
}

void YACReaderFlow3D::markSlide(int index, YACReader::YACReaderComicReadStatus status)
{
    startAnimationTimer();
    marks[index] = status;
}

void YACReaderFlow3D::unmarkSlide(int index)
{
    startAnimationTimer();
    marks[index] = YACReader::Unread;
}

void YACReaderFlow3D::setSlideSize(QSize size)
{
    Q_UNUSED(size);
}

void YACReaderFlow3D::clear()
{
    reset();
}

void YACReaderFlow3D::setCenterIndex(unsigned int index)
{
    setCurrentIndex(index);
}

void YACReaderFlow3D::showSlide(int index)
{
    setCurrentIndex(index);
}

int YACReaderFlow3D::centerIndex()
{
    return currentSelected;
}

void YACReaderFlow3D::updateMarks() { }

void YACReaderFlow3D::render()
{
    requestRender();
}

void YACReaderFlow3D::resizeGL(int width, int height)
{
    Q_UNUSED(width);
    Q_UNUSED(height);
    // No-op for RHI - handled automatically
}

void YACReaderFlow3D::setFlowRightToLeft(bool b)
{
    flowRightToLeft = b;
}

void YACReaderFlow3D::setBackgroundColor(const QColor &color)
{
    backgroundColor = color;
    requestRender();
}

void YACReaderFlow3D::setTextColor(const QColor &color)
{
    textColor = color;
    overlayTextureDirty = true;
    requestRender();
}

void YACReaderFlow3D::setRibbonImages(const QImage &readImage, const QImage &readingImage)
{
    readRibbonImage = readImage.convertToFormat(QImage::Format_RGBA8888);
    readingRibbonImage = readingImage.convertToFormat(QImage::Format_RGBA8888);
#ifdef YACREADER_LIBRARY
    ribbonTexturesDirty = true;
#else
    ribbonTexturesDirty = false;
#endif

    requestRender();
}

// Event handlers
void YACReaderFlow3D::wheelEvent(QWheelEvent *event)
{
    Movement m = getMovement(event);
    switch (m) {
    case None:
        return;
    case Forward:
        showNext();
        break;
    case Backward:
        showPrevious();
        break;
    default:
        break;
    }
}

void YACReaderFlow3D::keyPressEvent(QKeyEvent *event)
{
    if ((event->key() == Qt::Key_Left && !flowRightToLeft) || (event->key() == Qt::Key_Right && flowRightToLeft)) {
        if (event->modifiers() == Qt::ControlModifier)
            setCurrentIndex((currentSelected - 10 < 0) ? 0 : currentSelected - 10);
        else
            showPrevious();
        event->accept();
        return;
    }

    if ((event->key() == Qt::Key_Right && !flowRightToLeft) || (event->key() == Qt::Key_Left && flowRightToLeft)) {
        if (event->modifiers() == Qt::ControlModifier)
            setCurrentIndex((currentSelected + 10 >= numObjects) ? numObjects - 1 : currentSelected + 10);
        else
            showNext();
        event->accept();
        return;
    }

    if (event->key() == Qt::Key_Up) {
        return;
    }

    event->ignore();
}

void YACReaderFlow3D::mousePressEvent(QMouseEvent *event)
{
    // A click does not give keyboard focus to an embedded child window (Windows only activates
    // the top-level window), so request it here to keep the arrow keys working.
    if (QGuiApplication::focusWindow() != this)
        requestActivate();

    if (currentRenderTarget() == nullptr) {
        event->ignore();
        return;
    }

    if (event->button() == Qt::LeftButton && currentSelected >= 0 && currentSelected < images.size()) {
        auto position = event->position();
        QVector3D intersection = getPlaneIntersection(position.x(), position.y(), images[currentSelected]);
        if ((intersection.x() > 0.5 && !flowRightToLeft) || (intersection.x() < -0.5 && flowRightToLeft)) {
            showNext();
        } else if ((intersection.x() < -0.5 && !flowRightToLeft) || (intersection.x() > 0.5 && flowRightToLeft)) {
            showPrevious();
        }
    } else {
        QWindow::mousePressEvent(event);
    }
}

void YACReaderFlow3D::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (currentRenderTarget() == nullptr) {
        event->ignore();
        return;
    }

    if (currentSelected >= 0 && currentSelected < images.size()) {
        auto position = event->position();
        QVector3D intersection = getPlaneIntersection(position.x(), position.y(), images[currentSelected]);

        if (intersection.x() < 0.5 && intersection.x() > -0.5) {
            emit selected(centerIndex());
            event->accept();
        }
    }
}

QVector3D YACReaderFlow3D::getPlaneIntersection(int x, int y, YACReader3DImageRHI plane)
{
    // Simplified for now - proper ray-plane intersection calculation needed
    // This requires access to the viewport and matrices
    const QSize outputSize = currentRenderTarget()->pixelSize();

    QMatrix4x4 m_projection;
    m_projection.perspective(config.zoom, float(outputSize.width()) / float(outputSize.height()), 1.0, 200.0);

    QMatrix4x4 m_modelview;
    m_modelview.translate(config.cfX, config.cfY, config.cfZ);
    m_modelview.rotate(config.cfRX, 1, 0, 0);
    m_modelview.rotate(viewRotate * config.viewAngle + config.cfRY, 0, 1, 0);
    m_modelview.rotate(config.cfRZ, 0, 0, 1);
    m_modelview.translate(plane.current.x, plane.current.y, plane.current.z);
    m_modelview.rotate(plane.current.rot, 0, 1, 0);
    m_modelview.scale(plane.width, plane.height, 1.0f);

    const qreal scale = devicePixelRatio();
    QVector3D ray_origin(x * scale, y * scale, 0);
    QVector3D ray_end(x * scale, y * scale, 1.0);

    ray_origin = ray_origin.unproject(m_modelview, m_projection, QRect(0, 0, outputSize.width(), outputSize.height()));
    ray_end = ray_end.unproject(m_modelview, m_projection, QRect(0, 0, outputSize.width(), outputSize.height()));

    QVector3D ray_vector = ray_end - ray_origin;

    QVector3D plane_origin(-0.5f, -0.5f, 0);
    QVector3D plane_vektor_1 = QVector3D(0.5f, -0.5f, 0) - plane_origin;
    QVector3D plane_vektor_2 = QVector3D(-0.5f, 0.5f, 0) - plane_origin;

    double intersection_LES_determinant = ((plane_vektor_1.x() * plane_vektor_2.y() * (-1) * ray_vector.z()) +
                                           (plane_vektor_2.x() * (-1) * ray_vector.y() * plane_vektor_1.z()) +
                                           ((-1) * ray_vector.x() * plane_vektor_1.y() * plane_vektor_2.z()) -
                                           ((-1) * ray_vector.x() * plane_vektor_2.y() * plane_vektor_1.z()) -
                                           (plane_vektor_1.x() * (-1) * ray_vector.y() * plane_vektor_2.z()) -
                                           (plane_vektor_2.x() * plane_vektor_1.y() * (-1) * ray_vector.z()));

    QVector3D det = ray_origin - plane_origin;

    double intersection_ray_determinant = ((plane_vektor_1.x() * plane_vektor_2.y() * det.z()) +
                                           (plane_vektor_2.x() * det.y() * plane_vektor_1.z()) +
                                           (det.x() * plane_vektor_1.y() * plane_vektor_2.z()) -
                                           (det.x() * plane_vektor_2.y() * plane_vektor_1.z()) -
                                           (plane_vektor_1.x() * det.y() * plane_vektor_2.z()) -
                                           (plane_vektor_2.x() * plane_vektor_1.y() * det.z()));

    return ray_origin + ray_vector * (intersection_ray_determinant / intersection_LES_determinant);
}

void YACReaderFlow3D::updateIndexLabel()
{
    int currentDisplay = currentSelected + 1;
    int totalDisplay = numObjects;

    if (indexLabelState.current != currentDisplay || indexLabelState.total != totalDisplay) {
        indexLabelState.current = currentDisplay;
        indexLabelState.total = totalDisplay;
        overlayTextureDirty = true;
    }
}

void YACReaderFlow3D::updateIndexLabelStyle()
{
    // The font size follows the window size
    overlayTextureDirty = true;
}

void YACReaderFlow3D::syncOverlayTexture(QRhiResourceUpdateBatch *batch)
{
    const qreal dpr = devicePixelRatio();
    if (!overlayTextureDirty && scene.overlayTexture && overlayTextureDevicePixelRatio == dpr)
        return;
    if (!m_rhi || !batch)
        return;

    QString overlayText = QString("%1/%2").arg(indexLabelState.current).arg(indexLabelState.total);
#if defined(YACREADER_RHI_PERF)
    if (lastRenderMs > 0.0)
        overlayText += QString("\nR: %1 ms").arg(lastRenderMs, 0, 'f', 2);
#endif

    int fontSize = static_cast<int>((width() + height()) * 0.010);
    if (fontSize < 10)
        fontSize = 10;
    const QFont font("Arial", fontSize);

    const QSize logicalSize = QFontMetrics(font).size(0, overlayText);
    if (logicalSize.isEmpty())
        return;

    QImage image(logicalSize * dpr, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(dpr);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::TextAntialiasing);
        painter.setFont(font);
        painter.setPen(textColor);
        painter.drawText(QRect(QPoint(0, 0), logicalSize), Qt::AlignLeft | Qt::AlignTop, overlayText);
    }
    // The pipeline blends with straight (non-premultiplied) alpha
    image = image.convertToFormat(QImage::Format_RGBA8888);

    if (!scene.overlayTexture || scene.overlayTexture->pixelSize() != image.size()) {
        if (scene.overlayTexture) {
            removeCachedShaderBindings(scene.overlayTexture.get());
            scene.overlayTexture.reset();
        }
        // Mipmapped like the other textures: the shared sampler uses mipmap filtering
        std::unique_ptr<QRhiTexture> texture(m_rhi->newTexture(QRhiTexture::RGBA8, image.size(), 1, QRhiTexture::MipMapped | QRhiTexture::UsedWithGenerateMips));
        if (!texture->create()) {
            qWarning() << "YACReaderFlow3D: Failed to create index label texture";
            return;
        }
        scene.overlayTexture = std::move(texture);
    }

    batch->uploadTexture(scene.overlayTexture.get(), image);
    batch->generateMips(scene.overlayTexture.get());

    overlayTextureDevicePixelRatio = dpr;
    overlayTextureDirty = false;
}
