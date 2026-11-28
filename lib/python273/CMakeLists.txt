# CPython 2.7.3 is vendored as an unchanged upstream source archive.
FetchContent_Declare(python273_source
    URL "${CMAKE_CURRENT_SOURCE_DIR}/Python-2.7.3.tgz"
    URL_HASH SHA256=d4c20f2b5faf95999fd5fecb3f7d32071b0820516224a6d2b72932ab47a1cb8e
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
)
FetchContent_MakeAvailable(python273_source)
set(python273_source "${python273_source_SOURCE_DIR}")

if(WIN32)
    if(NOT MSVC)
        message(FATAL_ERROR "The Windows CPython 2.7.3 build currently requires MSVC or clang-cl")
    endif()
    set(python273_config "${CMAKE_CURRENT_BINARY_DIR}/config")
    # The Windows extension loader expects activation-context hooks from
    # python27.dll. The statically embedded runtime uses built-in modules.
    file(READ "${python273_source}/PC/pyconfig.h" windows_config)
    string(REPLACE "#define HAVE_DYNAMIC_LOADING" "/* Dynamic extension loading disabled. */"
        windows_config "${windows_config}")
    file(CONFIGURE OUTPUT "${python273_config}/pyconfig.h" CONTENT "${windows_config}" @ONLY)
    configure_file("${python273_source}/PC/errmap.h" "${python273_config}/errmap.h" COPYONLY)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(python273_config "${CMAKE_CURRENT_BINARY_DIR}/config")
    file(MAKE_DIRECTORY "${python273_config}")
    # Reuse upstream platform detection; compilation itself belongs to CMake.
    # Do not run configure on every incremental CMake configure.
    set(config_key "${CMAKE_C_COMPILER}|${CMAKE_C_COMPILER_VERSION}|${CMAKE_SYSTEM_PROCESSOR}|${CMAKE_SIZEOF_VOID_P}")
    set(old_config_key "")
    if(EXISTS "${python273_config}/nxscriptpp-config-key.txt")
        file(READ "${python273_config}/nxscriptpp-config-key.txt" old_config_key)
    endif()
    if(NOT EXISTS "${python273_config}/pyconfig.h" OR NOT old_config_key STREQUAL config_key)
        message(STATUS "Configuring vendored CPython 2.7.3 platform headers")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env
                "CC=${CMAKE_C_COMPILER}" "CFLAGS=-std=gnu11"
                "${python273_source}/configure" --disable-shared
            WORKING_DIRECTORY "${python273_config}"
            OUTPUT_FILE "${python273_config}/configure-output.log"
            ERROR_FILE "${python273_config}/configure-error.log"
            RESULT_VARIABLE configure_result
        )
        if(NOT configure_result EQUAL 0)
            message(FATAL_ERROR "CPython 2.7.3 configure failed; see ${python273_config}/configure-error.log")
        endif()
        file(WRITE "${python273_config}/nxscriptpp-config-key.txt" "${config_key}")
    endif()
else()
    message(FATAL_ERROR "CPython 2.7.3 embedding supports Linux and Windows")
endif()

# Core source lists follow CPython's Makefile.pre.in. Build no interpreter exe,
# extension DLLs, test modules, or optional third-party dependencies.
set(parser_sources
    acceler grammar1 listnode node parser parsetok bitset metagrammar
    firstsets grammar pgen myreadline tokenizer
)
set(object_sources
    abstract boolobject bufferobject bytes_methods bytearrayobject capsule
    cellobject classobject cobject codeobject complexobject descrobject
    enumobject exceptions genobject fileobject floatobject frameobject
    funcobject intobject iterobject listobject longobject dictobject memoryobject
    methodobject moduleobject object obmalloc rangeobject setobject sliceobject
    stringobject structseq tupleobject typeobject weakrefobject unicodeobject
    unicodectype
)
set(python_sources
    _warnings Python-ast asdl ast bltinmodule ceval compile codecs errors frozen
    frozenmain future getargs getcompiler getcopyright getplatform getversion
    graminit import importdl marshal modsupport mystrtoul mysnprintf peephole
    pyarena pyctype pyfpe pymath pystate pythonrun random structmember symtable
    sysmodule traceback getopt pystrcmp pystrtod dtoa formatter_unicode
    formatter_string thread
)
set(module_sources
    getbuildinfo main gcmodule signalmodule threadmodule posixmodule
    errnomodule _sre _codecsmodule _weakref zipimport symtablemodule
)
list(TRANSFORM parser_sources PREPEND "${python273_source}/Parser/")
list(TRANSFORM object_sources PREPEND "${python273_source}/Objects/")
list(TRANSFORM python_sources PREPEND "${python273_source}/Python/")
list(TRANSFORM module_sources PREPEND "${python273_source}/Modules/")
set(python273_sources ${parser_sources} ${object_sources} ${python_sources} ${module_sources})
list(TRANSFORM python273_sources APPEND ".c")

if(WIN32)
    # Keep the archive pristine; adapt only the build-tree copy of this module.
    # See CPython issue 25759 and the wrapper's windows_crt.h.
    file(READ "${python273_source}/Modules/posixmodule.c" posix_source)
    string(REPLACE
        "#if defined _MSC_VER && _MSC_VER >= 1400\n"
        "#if defined _MSC_VER && _MSC_VER >= 1900\n#include \"windows_crt.h\"\n#elif defined _MSC_VER && _MSC_VER >= 1400\n"
        posix_source "${posix_source}"
    )
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/posixmodule.c"
        CONTENT "${posix_source}" @ONLY)
    list(REMOVE_ITEM python273_sources "${python273_source}/Modules/posixmodule.c")
    list(APPEND python273_sources "${CMAKE_CURRENT_BINARY_DIR}/posixmodule.c")

    # Apply the old CRT aliases after the headers so that the timezone
    # members declared by <sys/timeb.h> keep their original names.
    file(READ "${python273_source}/Modules/timemodule.c" time_source)
    string(REPLACE
        "#if defined(__BORLANDC__)\n/* These overrides not needed for Win32 */"
        "#if defined(__BORLANDC__) || defined(_MSC_VER)\n/* Use the underscored CRT aliases. */"
        time_source "${time_source}"
    )
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/timemodule.c"
        CONTENT "${time_source}" @ONLY)

    # A static executable can start without advapi32 already loaded. Python's
    # random module needs it when uncompyle6 imports the standard library.
    file(READ "${python273_source}/Python/random.c" random_source)
    string(REPLACE
        "/* Obtain handle to the DLL containing CryptoAPI. This should not fail. */\n    hAdvAPI32 = GetModuleHandle(\"advapi32.dll\");"
        "/* Keep the system CryptoAPI DLL loaded for the lifetime of the process. */\n    hAdvAPI32 = LoadLibraryExW(L\"advapi32.dll\", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);"
        random_source "${random_source}"
    )
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/random.c"
        CONTENT "${random_source}" @ONLY)
    list(REMOVE_ITEM python273_sources "${python273_source}/Python/random.c")
    list(APPEND python273_sources "${CMAKE_CURRENT_BINARY_DIR}/random.c")
endif()

add_library(python273 STATIC ${python273_sources} config.c)
add_library(Python273::Python ALIAS python273)
set_target_properties(python273 PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS ON
)
target_include_directories(python273 SYSTEM PUBLIC
    "${python273_config}"
    "${python273_source}/Include"
)
target_include_directories(python273 PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${python273_source}/Modules"
)
target_compile_definitions(python273 PRIVATE Py_BUILD_CORE)
# Propagate the static-library ABI to C++ consumers, especially on Windows.
target_compile_definitions(python273 PUBLIC Py_NO_ENABLE_SHARED)

if(WIN32)
    target_sources(python273 PRIVATE "${python273_source}/PC/getpathp.c")
    # Modern UCRT already supplies round(); do not build CPython's old fallback.
    target_compile_definitions(python273 PUBLIC HAVE_ROUND)
    target_compile_definitions(python273 PRIVATE PLATFORM="win32")
    # CPython 2.7 recursively visits basic blocks when compiling large functions.
    # Raise the stack reserve for host executables and keep the default commit size.
    target_link_options(python273 INTERFACE "LINKER:/STACK:8388608")
    target_link_libraries(python273 PRIVATE ws2_32 advapi32 shell32)
else()
    target_sources(python273 PRIVATE
        "${python273_source}/Modules/getpath.c"
        "${python273_source}/Python/dynload_shlib.c"
    )
    target_compile_options(python273 PRIVATE -fno-strict-aliasing -fwrapv)
    target_compile_definitions(python273 PRIVATE
        VERSION="2.7" PLATFORM="linux2" PREFIX="" EXEC_PREFIX=""
        VPATH="${python273_source}"
    )
    find_package(Threads REQUIRED)
    target_link_libraries(python273 PRIVATE Threads::Threads m ${CMAKE_DL_LIBS})
endif()

# Builtins required by the embedded decompiler and standard library.
set(runtime_modules
    _struct _collectionsmodule _functoolsmodule itertoolsmodule operator
    datetimemodule timemodule cStringIO binascii _randommodule cPickle _math
    md5module md5 shamodule sha256module sha512module unicodedata arraymodule
)
list(TRANSFORM runtime_modules PREPEND "${python273_source}/Modules/")
list(TRANSFORM runtime_modules APPEND ".c")
if(WIN32)
    list(REMOVE_ITEM runtime_modules "${python273_source}/Modules/timemodule.c")
    list(APPEND runtime_modules "${CMAKE_CURRENT_BINARY_DIR}/timemodule.c")
endif()
target_sources(python273 PRIVATE ${runtime_modules})

# Recent libc exports sinpi(); rename CPython's private helper in a build copy.
file(READ "${python273_source}/Modules/mathmodule.c" math_source)
string(REPLACE "sinpi(" "nx_python_sinpi(" math_source "${math_source}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/mathmodule.c" CONTENT "${math_source}" @ONLY)
target_sources(python273 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/mathmodule.c")
if(WIN32)
    target_sources(python273 PRIVATE
        "${python273_source}/PC/_subprocess.c"
        "${python273_source}/PC/msvcrtmodule.c"
    )
else()
    target_sources(python273 PRIVATE
        "${python273_source}/Modules/fcntlmodule.c"
        "${python273_source}/Modules/selectmodule.c"
    )
endif()
