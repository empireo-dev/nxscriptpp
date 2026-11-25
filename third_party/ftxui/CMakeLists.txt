# Unmodified MIT-licensed source, bundled so configuring does not need a download.
set(FTXUI_BUILD_DOCS OFF CACHE BOOL "Build FTXUI docs" FORCE)
set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "Build FTXUI examples" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "Build FTXUI tests" FORCE)
set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "Install FTXUI separately" FORCE)
FetchContent_Declare(ftxui
    URL "${CMAKE_CURRENT_SOURCE_DIR}/ftxui-7.0.3.tar.gz"
    URL_HASH SHA256=e7c62ffe19009759821b4f0f8df7f2a6fb83784c3a9f1477d81f56d3ee723c88
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
)
FetchContent_MakeAvailable(ftxui)
# Only the DOM and screen libraries are used. Asio owns the event loop.
set_target_properties(component PROPERTIES EXCLUDE_FROM_ALL TRUE)
