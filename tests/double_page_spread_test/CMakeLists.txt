# Double page spread test

qt_add_executable(double_page_spread_test
    main.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/double_page_spread.cpp
    ${PROJECT_SOURCE_DIR}/YACReader/double_page_spread.h
)
yacreader_apply_build_options(double_page_spread_test)
target_include_directories(double_page_spread_test PRIVATE
    ${PROJECT_SOURCE_DIR}/YACReader
)
target_link_libraries(double_page_spread_test PRIVATE
    Qt6::Core
    Qt6::Test
)
add_test(NAME double_page_spread_test COMMAND double_page_spread_test)
