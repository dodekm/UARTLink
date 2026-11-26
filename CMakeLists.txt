cmake_minimum_required(VERSION 3.16)
project(uartlink VERSION 2.1.0 LANGUAGES CXX)

add_library(uartlink STATIC src/uartlink.cpp)
target_include_directories(uartlink PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(uartlink PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(uartlink PRIVATE /W4 /permissive-)
else()
    target_compile_options(uartlink PRIVATE -Wall -Wextra -Wpedantic -Wconversion)
endif()

if(WIN32)
    add_library(uartlink_win32 STATIC platform/windows/win32_serial_port.cpp)
    target_include_directories(
        uartlink_win32
        PUBLIC
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
            "${CMAKE_CURRENT_SOURCE_DIR}/platform/windows")
    target_link_libraries(uartlink_win32 PUBLIC uartlink)
    target_compile_features(uartlink_win32 PUBLIC cxx_std_17)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(uartlink_tests tests/uartlink_tests.cpp)
    target_link_libraries(uartlink_tests PRIVATE uartlink)
    add_test(NAME uartlink_tests COMMAND uartlink_tests)

    add_executable(arduino_stream_tests tests/arduino_stream_tests.cpp)
    target_include_directories(
        arduino_stream_tests
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests/arduino_mock")
    target_link_libraries(arduino_stream_tests PRIVATE uartlink)
    target_compile_definitions(arduino_stream_tests PRIVATE ARDUINO=1)
    add_test(NAME arduino_stream_tests COMMAND arduino_stream_tests)

    add_executable(win32_timeout_config_tests tests/win32_timeout_config_tests.cpp)
    target_include_directories(
        win32_timeout_config_tests
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
            "${CMAKE_CURRENT_SOURCE_DIR}/platform/windows")
    target_compile_features(win32_timeout_config_tests PRIVATE cxx_std_17)
    add_test(NAME win32_timeout_config_tests COMMAND win32_timeout_config_tests)

    if(WIN32)
        add_executable(
            win32_serial_port_tests
            tests/win32_serial_port_tests.cpp
            tests/win32_mock/win32_api_mock.cpp
            platform/windows/win32_serial_port.cpp)
        target_include_directories(
            win32_serial_port_tests
            BEFORE PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/win32_mock")
        target_include_directories(
            win32_serial_port_tests
            PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/src"
                "${CMAKE_CURRENT_SOURCE_DIR}/platform/windows")
        target_link_libraries(win32_serial_port_tests PRIVATE uartlink)
        target_compile_features(win32_serial_port_tests PRIVATE cxx_std_17)
        add_test(NAME win32_serial_port_tests COMMAND win32_serial_port_tests)

        add_executable(nucleo_win32_bench EXCLUDE_FROM_ALL tests/hardware/nucleo_win32_bench.cpp)
        target_link_libraries(nucleo_win32_bench PRIVATE uartlink_win32)
    endif()
endif()

find_package(Doxygen QUIET)
if(DOXYGEN_FOUND)
    add_custom_target(
        docs
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_SOURCE_DIR}/build"
        COMMAND "${DOXYGEN_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Generating warning-clean UARTLink API documentation"
        VERBATIM)
endif()
