#ifndef __MAIN_WINDOW_VIEWER_H
#define __MAIN_WINDOW_VIEWER_H
#include "themable.h"
#include "yacreader_global.h"

#include <QAction>
#include <QCloseEvent>
#include <QMainWindow>
#include <QMouseEvent>
#include <QScrollArea>
#include <QSettings>
#include <QToolBar>
#include <QToolButton>

#ifdef Y_MAC_UI
#include "yacreader_macosx_toolbar.h"
#endif

#include "comic_db.h"

class Comic;
class Viewer;
class OptionsDialog;
class HelpAboutDialog;
class HttpVersionChecker;
class ShortcutsDialog;
class YACReaderSliderAction;
class YACReaderSlider;
class EditShortcutsDialog;

namespace YACReader {

class MainWindowViewer : public QMainWindow, protected Themable
{
    Q_OBJECT

public slots:
    void open();
    void open(QString path, ComicDB &comic, QList<ComicDB> &siblings);
    void open(QString path, qint64 comicId, qint64 libraryId, YACReader::OpenComicSource source);
    void openFolder();
    void openRecent();
    void openLatestComic();
    void openComicFromRecentAction(QAction *action);
    void saveImage();
    void extractPages();
    void toggleToolBars();
    void hideToolBars();
    void showToolBars();
    void enableActions();
    void disableActions();
    void disablePreviousNextComicActions();
    void toggleFullScreen();
    void toFullScreen();
    void toNormal();
    void loadConfiguration();
    void newVersion();
    void openPreviousComic();
    void openNextComic();
    void openLeftComic();
    void openRightComic();
    void openComicFromPath(QString pathFile);
    void openSiblingComic(QString pathFile);
    void openComic(QString pathFile);
    void openFolderFromPath(QString pathDir);
    void openFolderFromPath(QString pathFile, QString atFileName);
    void adjustToFullSizeSwitch();
    void fitToPageSwitch();
    void resetZoomLevel();
    void increasePageZoomLevel();
    void decreasePageZoomLevel();
    void reloadOptions();
    void updateContextMenuPolicy();
    void fitToWidth();
    void fitToHeight();
    void toggleWidthHeight();
    void checkNewVersion();
    void processReset();
    void setUpShortcutsManagement();
    void refreshPrevNextActions();

    void toggleFitToWidthSlider();

    // Escape key handling: either quits (default) or cancels the topmost active mode,
    // depending on the EscapeKeyBehavior setting.
    void onEscapePressed();

    /*void viewComic();
                void prev();
                void next();
                void updatePage();*/

private:
    //! State
    bool fullscreen;
    bool toolbars;
    bool fromMaximized;
    QByteArray geometryBeforeFullScreen;

    QString currentDirectory;
    QString currentComicPath;
    //! Widgets
    Viewer *viewer;
    // GoToDialog * goToDialog;
    OptionsDialog *optionsDialog;
    HelpAboutDialog *had;
    // ShortcutsDialog * shortcutsDialog;
    EditShortcutsDialog *editShortcutsDialog;

    //! ToolBars
#ifdef Y_MAC_UI
    YACReaderMacOSXToolbar *comicToolBar;
#else
    QToolBar *comicToolBar;
#endif

    //! Actions
    QAction *openAction;
#ifdef Q_OS_MACOS
    QAction *newInstanceAction; // needed in macos
#endif
    QAction *openFolderAction;
    QAction *openLatestComicAction;
    QList<QAction *> recentFilesActionList;
    QAction *clearRecentFilesAction;
    QAction *saveImageAction;
    QAction *extractPagesAction;
    QAction *openComicOnTheLeftAction;
    QAction *openComicOnTheRightAction;
    QAction *goToPageOnTheRightAction;
    QAction *goToPageOnTheLeftAction;
    QAction *adjustWidthAction;
    QAction *adjustHeightAction;
    QAction *goToPageAction;
    QAction *optionsAction;
    QAction *helpAboutAction;
    QAction *showMagnifyingGlassAction;
    QAction *setBookmarkAction;
    QAction *showBookmarksAction;
    QAction *leftRotationAction;
    QAction *rightRotationAction;
    QAction *showInfoAction;
    QAction *closeAction; // owns the Escape key; dispatches quit vs. cancel-mode
    QAction *exitAction; // File▸Close menu command, always quits

    // Cancels the topmost active mode (magnifier, translator, go-to-flow, fullscreen).
    // Returns true if a mode was cancelled, false if none was active.
    bool cancelActiveMode();
    QAction *doublePageAction;
    QAction *doubleMangaPageAction;
    QAction *continuousScrollAction;
    QAction *showShorcutsAction;
    QAction *showDictionaryAction;
    QAction *adjustToFullSizeAction;
    QAction *fitToPageAction;
    QAction *resetZoomAction;
    QAction *showZoomSliderlAction;
    QAction *increasePageZoomAction;
    QAction *decreasePageZoomAction;
    QAction *showFlowAction;
    QAction *showPageSliderAction;

    QAction *showEditShortcutsAction;

    QList<QAction *> mglassActions;
    QList<QAction *> loadedComicActions;

    QToolButton *openToolButton;

    YACReaderSlider *zoomSliderAction;

    HttpVersionChecker *versionChecker;
    QString previousComicPath;
    QString nextComicPath;
    //! Método que inicializa el interfaz.
    void setupUI();
    void createActions();
    QAction *addActionWithShortcut(const QString &text, const QString &shortcutKey);
    void createToolBars();
    void refreshRecentFilesActionList();
    void clearRecentFiles();
    void getSiblingComics(QString path, QString currentComic);
    void setActionsEnabled(bool enabled);
    void setMglassActionsEnabled(bool enabled);
    void setLoadedComicActionsEnabled(bool enabled);
    void syncModeActions(bool manga, bool continuousScroll);
    void applySavedReaderMode();
    void applyLibraryReaderMode(YACReader::FileType type);

    //! Manejadores de evento:
    // void resizeEvent(QResizeEvent * event);
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;

    QSettings *settings;

    ComicDB currentComicDB;
    QList<ComicDB> siblingComics;
    // a reading list can have a comic more than once, so the current comic is tracked by position
    qint32 currentSiblingIndex = -1;
    void storeCurrentComicInSiblings();
    bool isClient;
    QString startComicPath;
    quint64 libraryId;
    OpenComicSource source;

protected:
    void closeEvent(QCloseEvent *event) override;
    void sendComic();
    void updatePrevNextActions(bool thereIsPrevious, bool thereIsNext);
    void afterLaunchTasks();
    void applyTheme(const Theme &theme) override;

public:
    MainWindowViewer();
    ~MainWindowViewer() override;
};

}

#endif
