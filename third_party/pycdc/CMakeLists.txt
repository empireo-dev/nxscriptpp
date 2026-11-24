# Full upstream source snapshot, including its GPLv3 license and notices.
FetchContent_Declare(pycdc_source
    URL "${CMAKE_CURRENT_SOURCE_DIR}/pycdc-b4289760970dbc399684f1e155ec6d1ea1cc787e.tar.gz"
    URL_HASH SHA256=d7d8c53d37a1a586097145b532fca02535db2f2f0999b3b1e910133c9941bf31
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
    # Populate sources without adding upstream's command-line executables.
    SOURCE_SUBDIR nxscriptpp-library-only
)
FetchContent_MakeAvailable(pycdc_source)
include(patches.cmake)

file(GLOB opcode_sources CONFIGURE_DEPENDS "${pycdc_source_SOURCE_DIR}/bytes/python_*.cpp")
add_library(pycdc_embed STATIC
    "${pycdc_source_SOURCE_DIR}/bytecode.cpp"
    "${pycdc_source_SOURCE_DIR}/data.cpp"
    "${pycdc_source_SOURCE_DIR}/pyc_code.cpp"
    "${pycdc_source_SOURCE_DIR}/pyc_module.cpp"
    "${pycdc_source_SOURCE_DIR}/pyc_numeric.cpp"
    "${pycdc_source_SOURCE_DIR}/pyc_object.cpp"
    "${pycdc_source_SOURCE_DIR}/pyc_sequence.cpp"
    "${pycdc_source_SOURCE_DIR}/pyc_string.cpp"
    "${pycdc_source_SOURCE_DIR}/ASTNode.cpp"
    "${pycdc_source_SOURCE_DIR}/ASTree.cpp"
    ${opcode_sources}
)
add_library(Pycdc::Pycdc ALIAS pycdc_embed)
target_compile_features(pycdc_embed PUBLIC cxx_std_17)
target_include_directories(pycdc_embed PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(pycdc_embed SYSTEM PUBLIC "${pycdc_source_SOURCE_DIR}")
if(MSVC)
    target_compile_definitions(pycdc_embed PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
