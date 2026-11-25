# The fork owns its sources, repairs and static-library target. Keep a local
# committed snapshot so ordinary builds need neither Git nor a network fetch.
set(NXSCRIPTPP_PYCDCPLUS_SOURCE_DIR "" CACHE PATH "Optional pycdcplus checkout for active development")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/SOURCE.json")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/SOURCE.json" pycdcplus_pin)
string(JSON pycdcplus_archive GET "${pycdcplus_pin}" archive)
string(JSON pycdcplus_sha256 GET "${pycdcplus_pin}" sha256)
if(NXSCRIPTPP_PYCDCPLUS_SOURCE_DIR)
    FetchContent_Declare(pycdc_source SOURCE_DIR "${NXSCRIPTPP_PYCDCPLUS_SOURCE_DIR}")
else()
    FetchContent_Declare(pycdc_source
        URL "${CMAKE_CURRENT_SOURCE_DIR}/${pycdcplus_archive}"
        URL_HASH "SHA256=${pycdcplus_sha256}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
endif()
FetchContent_MakeAvailable(pycdc_source)
