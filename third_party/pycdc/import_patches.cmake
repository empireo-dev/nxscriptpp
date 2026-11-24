# Preserve Python 2.7 relative imports without mutating the shared name table.
file(READ "${source_dir}/ASTNode.h" source)
set(before [=[    ASTImport(PycRef<ASTNode> name, PycRef<ASTNode> fromlist)
        : ASTNode(NODE_IMPORT), m_name(std::move(name)), m_fromlist(std::move(fromlist)) { }]=])
set(after [=[    // nxscriptpp: retain the relative import level independently of the name.
    ASTImport(PycRef<ASTNode> name, PycRef<ASTNode> fromlist, int level = 0)
        : ASTNode(NODE_IMPORT), m_name(std::move(name)), m_fromlist(std::move(fromlist)),
          m_level(level) { }

    int level() const { return m_level; }]=])
string(FIND "${source}" "${after}" patched)
if(patched EQUAL -1)
    string(FIND "${source}" "${before}" location)
    if(location EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc import source changed: ASTNode.h replacement 0")
    endif()
    string(REPLACE "${before}" "${after}" source "${source}")
endif()
set(before [=[    PycRef<ASTNode> m_fromlist;
};]=])
set(after [=[    PycRef<ASTNode> m_fromlist;
    int m_level;
};]=])
string(FIND "${source}" "${after}" patched)
if(patched EQUAL -1)
    string(FIND "${source}" "${before}" location)
    if(location EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc import source changed: ASTNode.h replacement 1")
    endif()
    string(REPLACE "${before}" "${after}" source "${source}")
endif()
file(WRITE "${source_dir}/ASTNode.h" "${source}")
file(READ "${source_dir}/ASTree.cpp" source)
set(before [=[                if (mod->verCompare(2, 5) >= 0)
                    stack.pop();    // Level -- we don't care
                stack.push(new ASTImport(new ASTName(code->getName(operand)), fromlist));]=])
set(after [=[                int level = 0;
                if (mod->verCompare(2, 5) >= 0) {
                    // nxscriptpp: preserve Python 2.7 explicit relative imports.
                    const auto level_node = stack.top();
                    stack.pop();
                    if (mod->majorVer() == 2 && mod->minorVer() == 7) {
                        if (level_node.type() != ASTNode::NODE_OBJECT ||
                            level_node.cast<ASTObject>()->object().type() != PycObject::TYPE_INT)
                            throw std::runtime_error("invalid Python 2.7 import level");
                        level = level_node.cast<ASTObject>()->object().cast<PycInt>()->value();
                        if (level < -1)
                            throw std::runtime_error("invalid Python 2.7 import level");
                        if (level > 0 && (fromlist.type() != ASTNode::NODE_OBJECT ||
                            fromlist.cast<ASTObject>()->object() == Pyc_None))
                            throw std::runtime_error("unsupported relative import without from-list");
                    }
                }
                stack.push(new ASTImport(new ASTName(code->getName(operand)), fromlist, level));]=])
string(FIND "${source}" "${after}" patched)
if(patched EQUAL -1)
    string(FIND "${source}" "${before}" location)
    if(location EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc import source changed: ASTree.cpp replacement 0")
    endif()
    string(REPLACE "${before}" "${after}" source "${source}")
endif()
set(before [=[                pyc_output << "from ";
                if (import->name().type()]=])
set(after [=[                pyc_output << "from ";
                for (int level = import->level(); level > 0; --level)
                    pyc_output << '.';
                if (import->name().type()]=])
string(FIND "${source}" "${after}" patched)
if(patched EQUAL -1)
    string(FIND "${source}" "${before}" location)
    if(location EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc import source changed: ASTree.cpp replacement 1")
    endif()
    string(REPLACE "${before}" "${after}" source "${source}")
endif()
set(before [=[                        pyc_output << "from ";
                        if (import->name().type()]=])
set(after [=[                        pyc_output << "from ";
                        for (int level = import->level(); level > 0; --level)
                            pyc_output << '.';
                        if (import->name().type()]=])
string(FIND "${source}" "${after}" patched)
if(patched EQUAL -1)
    string(FIND "${source}" "${before}" location)
    if(location EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc import source changed: ASTree.cpp replacement 2")
    endif()
    string(REPLACE "${before}" "${after}" source "${source}")
endif()
# IMPORT_FROM leaves its module on the stack for each binding. Module-scope
# STORE_NAME already appends these stores; local/global/cell stores must too.
foreach(store_case STORE_FAST STORE_GLOBAL STORE_DEREF)
    string(FIND "${source}" "        case Pyc::${store_case}_A:" begin)
    if(begin EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc import store case changed: ${store_case}")
    endif()
    string(SUBSTRING "${source}" ${begin} -1 suffix)
    string(FIND "${suffix}" "\n" label_end)
    math(EXPR body_begin "${label_end} + 1")
    string(SUBSTRING "${suffix}" ${body_begin} -1 body)
    string(FIND "${body}" "        case Pyc::" end)
    if(NOT end EQUAL -1)
        math(EXPR end "${end} + ${body_begin}")
    endif()
    if(end EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc import store end changed: ${store_case}")
    endif()
    string(SUBSTRING "${suffix}" 0 ${end} part)
    set(before [=[if (value.type() == ASTNode::NODE_CHAINSTORE) {]=])
    set(after [=[if (mod->majorVer() == 2 && mod->minorVer() == 7 &&
                        value.type() == ASTNode::NODE_NAME &&
                        stack.top().type() == ASTNode::NODE_IMPORT) {
                        // nxscriptpp: bind function-scope from-import names.
                        stack.top().cast<ASTImport>()->add_store(new ASTStore(value, name));
                    } else if (value.type() == ASTNode::NODE_CHAINSTORE) {]=])
    string(FIND "${part}" "${after}" patched)
    if(patched EQUAL -1)
        string(FIND "${part}" "${before}" location)
        if(location EQUAL -1)
            message(FATAL_ERROR "Pinned pycdc import binding changed: ${store_case}")
        endif()
        string(REPLACE "${before}" "${after}" replacement "${part}")
        string(REPLACE "${part}" "${replacement}" source "${source}")
    endif()
endforeach()
file(WRITE "${source_dir}/ASTree.cpp" "${source}")
