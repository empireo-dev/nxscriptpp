# The unchanged source archive and license are vendored for offline builds.
set(ZLIB_BUILD_SHARED OFF CACHE BOOL "Build zlib shared library" FORCE)
set(ZLIB_BUILD_STATIC ON CACHE BOOL "Build zlib static library" FORCE)
set(ZLIB_BUILD_TESTING OFF CACHE BOOL "Build zlib examples and tests" FORCE)
set(ZLIB_INSTALL OFF CACHE BOOL "Install standalone zlib" FORCE)
FetchContent_Declare(zlib_source
    URL "${CMAKE_CURRENT_SOURCE_DIR}/zlib-1.4.tar.xz"
    URL_HASH SHA256=4f11c512053d7bab8d9e9b89bde3575add3e4c50a383b42ef6cb837035fc5a7c
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
)
FetchContent_MakeAvailable(zlib_source)
