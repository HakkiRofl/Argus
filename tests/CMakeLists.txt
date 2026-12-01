# argus_tests — юнит-тесты ядра (doctest).

add_executable(argus_tests
    test_main.cpp
    easing_tests.cpp
    yuv_tests.cpp
    jpeg_tests.cpp
    tracker_tests.cpp
    mailbox_tests.cpp
    gallery_tests.cpp
)
argus_set_target_warnings(argus_tests)

target_link_libraries(argus_tests PRIVATE argus_core doctest::doctest)

add_test(NAME argus_tests COMMAND argus_tests)
set_tests_properties(argus_tests PROPERTIES WORKING_DIRECTORY "${ARGUS_ROOT}")