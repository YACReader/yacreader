# Smooth scroller test

qt_add_executable(smooth_scroller_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/smooth_scroller.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/smooth_scroller.h
)
yacreader_apply_build_options(smooth_scroller_test)
target_include_directories(smooth_scroller_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
)
target_link_libraries(smooth_scroller_test PRIVATE
    Qt6::Widgets
    Qt6::Test
)
add_test(NAME smooth_scroller_test COMMAND smooth_scroller_test)
set_tests_properties(smooth_scroller_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
