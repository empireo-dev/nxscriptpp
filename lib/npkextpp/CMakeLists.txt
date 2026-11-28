set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/SOURCE.json")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/SOURCE.json" npkextpp_pin)
string(JSON npkextpp_archive GET "${npkextpp_pin}" archive)
string(JSON npkextpp_sha256 GET "${npkextpp_pin}" sha256)

set(NPKEXTPP_BUILD_APP OFF)
set(NPKEXTPP_BUILD_PIPELINE OFF)
set(NPKEXTPP_BUILD_TESTS OFF)
FetchContent_Declare(npkextpp_source
    URL "${CMAKE_CURRENT_SOURCE_DIR}/${npkextpp_archive}"
    URL_HASH "SHA256=${npkextpp_sha256}"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(npkextpp_source)
