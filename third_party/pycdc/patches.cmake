# Embedding changes are applied only to extracted build-tree files. The source
# archive remains unchanged. Each patch is guarded for incremental configure.
set(source_dir "${pycdc_source_SOURCE_DIR}")

file(READ "${source_dir}/pyc_module.h" header)
if(NOT header MATCHES "loadFromData")
    string(REPLACE "enum PycMagic {" "class PycData;\n\nenum PycMagic {" header "${header}")
    string(REPLACE "    void loadFromFile(const char* filename);"
        "    void loadFromFile(const char* filename);\n    void loadFromData(PycData& input);" header "${header}")
    file(WRITE "${source_dir}/pyc_module.h" "${header}")
endif()

file(READ "${source_dir}/pyc_module.cpp" module)
if(NOT module MATCHES "PycModule::loadFromData")
    file(APPEND "${source_dir}/pyc_module.cpp" [=[

// nxscriptpp embedding: read a .pyc from an existing memory-backed reader.
void PycModule::loadFromData(PycData& input)
{
    m_code = nullptr;
    m_interns.clear();
    m_refs.clear();
    setVersion(input.get32());
    if (!isValid())
        throw std::runtime_error("invalid pycdc bytecode magic");
    const int flags = verCompare(3, 7) >= 0 ? input.get32() : 0;
    if (flags & 1) {
        input.get32();
        input.get32();
    } else {
        input.get32();
        if (verCompare(3, 3) >= 0)
            input.get32();
    }
    m_code = LoadObject(&input, this).cast<PycCode>();
}
]=])
endif()

file(READ "${source_dir}/data.cpp" data)
if(data MATCHES "std::exit\\(1\\)")
    string(PREPEND data "// nxscriptpp embedding: report read failures with exceptions.\n#include <stdexcept>\n")
    string(REPLACE "std::exit(1);" "throw std::runtime_error(\"truncated pycdc input\");" data "${data}")
    string(REPLACE "if (m_pos + bytes > m_size)"
        "if (bytes < 0 || m_pos > m_size || bytes > m_size - m_pos)" data "${data}")
    file(WRITE "${source_dir}/data.cpp" "${data}")
endif()

file(READ "${source_dir}/ASTree.h" ast_header)
if(NOT ast_header MATCHES "reset_decompiler_state")
    string(REPLACE "#endif" "void reset_decompiler_state() noexcept;\n\n#endif" ast_header "${ast_header}")
    file(WRITE "${source_dir}/ASTree.h" "${ast_header}")
endif()
file(READ "${source_dir}/ASTree.cpp" ast)
if(NOT ast MATCHES "reset_decompiler_state")
    file(APPEND "${source_dir}/ASTree.cpp" [=[

// nxscriptpp embedding: restore per-script globals between sequential calls,
// including when a previous decompilation threw before normal cleanup.
void reset_decompiler_state() noexcept
{
    cleanBuild = true;
    inLambda = false;
    printDocstringAndGlobals = false;
    printClassDocstring = true;
    cur_indent = -1;
    node_seen.clear();
    code_seen.clear();
}
]=])
endif()

include("${CMAKE_CURRENT_LIST_DIR}/numeric_patches.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/closure_patches.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/decorator_patches.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/return_patches.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/import_patches.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/branch_patches.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/value_patches.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/loop_patches.cmake")

include("${CMAKE_CURRENT_LIST_DIR}/lambda_patches.cmake")
