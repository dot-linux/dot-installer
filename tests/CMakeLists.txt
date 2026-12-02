find_package(GTest REQUIRED)
include(GoogleTest)

add_executable(installer-tests
    disks_test.cpp
    installer_test.cpp
    installjob_test.cpp
    keepawake_test.cpp
    languages_test.cpp
    partitioning_test.cpp
    timezones_test.cpp
    window_test.cpp
)
target_link_libraries(installer-tests PRIVATE installer-service installer-ui GTest::gtest_main)
target_compile_definitions(installer-tests PRIVATE FAKE_DOT_INSTALL="${CMAKE_CURRENT_SOURCE_DIR}/fake-dot-install")
gtest_discover_tests(installer-tests)

add_executable(installer-capture capture.cpp)
target_link_libraries(installer-capture PRIVATE installer-ui)
