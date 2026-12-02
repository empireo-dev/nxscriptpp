cmake_minimum_required(VERSION 3.25)

project(nxscriptpp VERSION 0.9.2 LANGUAGES C CXX)

set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(BUILD_SHARED_LIBS OFF)

if(WIN32)
    # Boost.Asio and the application target the Windows 10 API.
    add_compile_definitions("$<$<COMPILE_LANGUAGE:CXX>:_WIN32_WINNT=0x0A00>")
    set(nxscriptpp_platform_suffix "-win")
endif()

include(FetchContent)
set(BOOST_INCLUDE_LIBRARIES asio process)
set(BOOST_PROCESS_USE_STD_FS ON CACHE BOOL "Use the standard filesystem with Boost.Process" FORCE)
FetchContent_Declare(Boost
    URL https://github.com/boostorg/boost/releases/download/boost-1.92.0/boost-1.92.0-cmake.tar.xz
    URL_HASH SHA256=9bed76128d4e46755dbe818487788c6fceb6f72b378f4daa49b7e1e600d9088d
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    TIMEOUT 180
)
FetchContent_MakeAvailable(Boost)

add_subdirectory(lib/ftxui)
add_subdirectory(lib/zlib)
add_subdirectory(lib/python273)
add_subdirectory(lib/pycdc)

if(MSVC)
    # FetchContent supplies the actual Boost library names to CMake.
    add_compile_definitions(BOOST_ALL_NO_LIB)
endif()

add_library(cli11 INTERFACE)
add_library(CLI11::CLI11 ALIAS cli11)
target_include_directories(cli11 SYSTEM INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/cli11"
)

add_subdirectory(lib/npkextpp)
add_compile_definitions(NXSCRIPTPP_VERSION="${PROJECT_VERSION}")
add_library(nxscriptpp_archive STATIC src/archive/archive_input.cpp)
target_compile_features(nxscriptpp_archive PUBLIC cxx_std_23)
target_link_libraries(nxscriptpp_archive PUBLIC npk::core)

# The generator expression also suppresses the implicit configuration
# subdirectory when using a multi-config generator.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY
    "${CMAKE_CURRENT_SOURCE_DIR}/out/bin${nxscriptpp_platform_suffix}$<$<CONFIG:Debug>:-debug>"
)

add_executable(nxscriptpp
    src/archive/archive_pack.cpp
    src/main.cpp
    src/options.cpp
    src/master.cpp
    src/core_count.cpp
    src/ui/dashboard.cpp
    src/ui/terminal.cpp
    src/ui/text.cpp
    src/ipc/protocol.cpp
    src/worker/worker.cpp
    src/worker/job_io.cpp
    src/worker/tools/verify.cpp
    src/worker/tools/literal_compaction.cpp
    src/worker/tools/python_tools.cpp
    src/worker/tools/pycdc.cpp
    src/worker/tools/rotor.cpp
    src/worker/tools/opcode.cpp
    src/worker/tools/marshal.cpp
    lib/rotor/rotor_core.c
    src/worker/worker_main.cpp
)
target_compile_features(nxscriptpp PRIVATE cxx_std_23)
target_compile_options(nxscriptpp PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
target_include_directories(nxscriptpp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(nxscriptpp PRIVATE nxscriptpp_archive ftxui::dom ftxui::screen CLI11::CLI11 Boost::asio Boost::process Python273::Python Pycdc::Pycdc ZLIB::ZLIBSTATIC)
if(WIN32)
    target_sources(nxscriptpp PRIVATE src/ui/windows_launch.cpp)
    target_link_libraries(nxscriptpp PRIVATE shell32)
endif()

option(NXSCRIPTPP_BUILD_TESTS "Build focused native transformation tests" OFF)
if(NXSCRIPTPP_BUILD_TESTS)
    enable_testing()
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/tests")
    add_executable(ui_tests tests/ui_test.cpp src/ui/dashboard.cpp src/ui/terminal.cpp src/ui/text.cpp)
    target_compile_features(ui_tests PRIVATE cxx_std_23)
    target_compile_options(ui_tests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
    target_include_directories(ui_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(ui_tests PRIVATE Boost::asio ftxui::dom ftxui::screen)
    add_test(NAME terminal_dashboard COMMAND ui_tests)
    add_executable(ui_preview tools/preview_ui.cpp src/ui/dashboard.cpp src/ui/terminal.cpp src/ui/text.cpp)
    target_compile_features(ui_preview PRIVATE cxx_std_23)
    target_compile_options(ui_preview PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
    target_include_directories(ui_preview PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(ui_preview PRIVATE Boost::asio ftxui::dom ftxui::screen)
    add_executable(statistics_tests tests/statistics_test.cpp)
    target_compile_features(statistics_tests PRIVATE cxx_std_23)
    target_include_directories(statistics_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_test(NAME run_statistics COMMAND statistics_tests)
    add_executable(opcode_tests
        tests/opcode_test.cpp
        src/worker/tools/opcode.cpp
        src/worker/tools/marshal.cpp
    )
    target_compile_features(opcode_tests PRIVATE cxx_std_23)
    target_include_directories(opcode_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_test(NAME opcode_restoration COMMAND opcode_tests)
    add_executable(python_tests
        tests/python_test.cpp
        src/worker/tools/verify.cpp
        src/worker/tools/literal_compaction.cpp
        src/worker/tools/python_tools.cpp
        src/worker/tools/marshal.cpp
    )
    target_compile_features(python_tests PRIVATE cxx_std_23)
    target_include_directories(python_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(python_tests PRIVATE Python273::Python ZLIB::ZLIBSTATIC)
    add_test(NAME python_tools COMMAND python_tests)
    add_executable(verify_candidate EXCLUDE_FROM_ALL
        tools/verify_candidate.cpp
        src/worker/tools/verify.cpp
        src/worker/tools/literal_compaction.cpp
        src/worker/tools/python_tools.cpp
        src/worker/tools/marshal.cpp
    )
    target_compile_features(verify_candidate PRIVATE cxx_std_23)
    target_include_directories(verify_candidate PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(verify_candidate PRIVATE Python273::Python ZLIB::ZLIBSTATIC)
    add_executable(exception_tests tests/exception_test.cpp
        src/worker/tools/python_tools.cpp src/worker/tools/verify.cpp
        src/worker/tools/literal_compaction.cpp src/worker/tools/marshal.cpp)
    target_compile_features(exception_tests PRIVATE cxx_std_23)
    target_include_directories(exception_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(exception_tests PRIVATE Python273::Python ZLIB::ZLIBSTATIC)
    add_test(NAME uncompyle_exception_flow COMMAND exception_tests)
    add_executable(verify_tests tests/verify_test.cpp src/worker/tools/verify.cpp)
    target_compile_features(verify_tests PRIVATE cxx_std_23)
    target_include_directories(verify_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(verify_tests PRIVATE Python273::Python)
    add_test(NAME staged_verification COMMAND verify_tests)
    add_executable(numeric_tests tests/numeric_test.cpp src/worker/tools/pycdc.cpp src/worker/tools/verify.cpp)
    target_compile_features(numeric_tests PRIVATE cxx_std_23)
    target_include_directories(numeric_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(numeric_tests PRIVATE Python273::Python Pycdc::Pycdc)
    add_test(NAME pycdc_numeric_rendering COMMAND numeric_tests)
    add_executable(string_tests tests/string_test.cpp src/worker/tools/pycdc.cpp
        src/worker/tools/python_tools.cpp src/worker/tools/literal_compaction.cpp
        src/worker/tools/verify.cpp src/worker/tools/marshal.cpp)
    target_compile_features(string_tests PRIVATE cxx_std_23)
    target_include_directories(string_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(string_tests PRIVATE Python273::Python Pycdc::Pycdc ZLIB::ZLIBSTATIC)
    add_test(NAME decompiler_string_rendering COMMAND string_tests)
    add_executable(branch_tests tests/branch_test.cpp src/worker/tools/pycdc.cpp
        src/worker/tools/python_tools.cpp src/worker/tools/verify.cpp
        src/worker/tools/literal_compaction.cpp src/worker/tools/marshal.cpp)
    target_compile_features(branch_tests PRIVATE cxx_std_23)
    target_include_directories(branch_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(branch_tests PRIVATE Python273::Python Pycdc::Pycdc ZLIB::ZLIBSTATIC)
    add_test(NAME pycdc_branch_reconstruction COMMAND branch_tests)
    add_executable(pycdc_tests tests/pycdc_test.cpp src/worker/tools/pycdc.cpp
        src/worker/tools/python_tools.cpp src/worker/tools/verify.cpp
        src/worker/tools/literal_compaction.cpp src/worker/tools/marshal.cpp)
    target_compile_features(pycdc_tests PRIVATE cxx_std_23)
    target_include_directories(pycdc_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(pycdc_tests PRIVATE Python273::Python Pycdc::Pycdc ZLIB::ZLIBSTATIC)
    add_test(NAME pycdc_tool_regressions COMMAND pycdc_tests)
    add_executable(compound_tests tests/compound_test.cpp src/master.cpp src/core_count.cpp
        src/archive/archive_pack.cpp src/ipc/protocol.cpp
        src/worker/worker.cpp src/worker/worker_main.cpp src/worker/job_io.cpp
        src/worker/tools/python_tools.cpp src/worker/tools/verify.cpp src/worker/tools/literal_compaction.cpp
        src/worker/tools/pycdc.cpp src/worker/tools/rotor.cpp src/worker/tools/opcode.cpp src/worker/tools/marshal.cpp
        lib/rotor/rotor_core.c)
    target_compile_features(compound_tests PRIVATE cxx_std_23)
    target_include_directories(compound_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(compound_tests PRIVATE nxscriptpp_archive Boost::asio Boost::process Python273::Python Pycdc::Pycdc ZLIB::ZLIBSTATIC)
    add_test(NAME compound_flows COMMAND compound_tests)
    set_tests_properties(compound_flows PROPERTIES TIMEOUT 90)
    add_executable(recovery_tests tests/recovery_test.cpp src/master.cpp src/ipc/protocol.cpp)
    target_compile_features(recovery_tests PRIVATE cxx_std_23)
    target_include_directories(recovery_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(recovery_tests PRIVATE nxscriptpp_archive Boost::asio Boost::process)
    add_test(NAME worker_crash_recovery COMMAND recovery_tests)
    set_tests_properties(worker_crash_recovery PROPERTIES TIMEOUT 20)
endif()
