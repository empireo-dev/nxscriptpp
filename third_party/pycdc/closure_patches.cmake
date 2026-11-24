# Python 2.7 closure stack semantics. Applied only to the extracted snapshot.
file(READ "${source_dir}/ASTree.cpp" ast)
if(NOT ast MATCHES "nxscriptpp: Python 2.7 closure stack")
    set(before [=[        case Pyc::LOAD_CLOSURE_A:
            /* Ignore this */
            break;]=])
    set(after [=[        case Pyc::LOAD_CLOSURE_A:
            if (mod->majorVer() == 2 && mod->minorVer() == 7)
                stack.push(new ASTName(code->getCellVar(mod, operand)));
            break;]=])
    string(FIND "${ast}" "${before}" location)
    if(location EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc LOAD_CLOSURE shape changed")
    endif()
    string(REPLACE "${before}" "${after}" ast "${ast}")
    set(before [=[                ASTFunction::defarg_t defArgs, kwDefArgs;]=])
    set(after [=[                // nxscriptpp: Python 2.7 closure stack; cells precede defaults.
                if (mod->majorVer() == 2 && mod->minorVer() == 7 && opcode == Pyc::MAKE_CLOSURE_A) {
                    auto cells = stack.top();
                    if (!cells || cells->type() != ASTNode::NODE_TUPLE)
                        throw std::runtime_error("invalid Python 2.7 closure tuple");
                    auto child = fun_code.cast<ASTObject>()->object().cast<PycCode>();
                    const auto& values = cells.cast<ASTTuple>()->values();
                    if (values.size() != static_cast<size_t>(child->freeVars()->size()))
                        throw std::runtime_error("invalid Python 2.7 closure count");
                    for (size_t i = 0; i < values.size(); ++i)
                        if (!values[i] || values[i]->type() != ASTNode::NODE_NAME ||
                            values[i].cast<ASTName>()->name()->strValue() != child->freeVars()->get(i).cast<PycString>()->strValue())
                            throw std::runtime_error("unsupported Python 2.7 closure binding");
                    stack.pop();
                }
                ASTFunction::defarg_t defArgs, kwDefArgs;]=])
    string(FIND "${ast}" "${before}" location)
    if(location EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc MAKE_CLOSURE shape changed")
    endif()
    string(REPLACE "${before}" "${after}" ast "${ast}")
    file(WRITE "${source_dir}/ASTree.cpp" "${ast}")
endif()

# std::stack::top/pop on an empty AST block stack is undefined behavior.
# Report failed reconstruction through the adapter's existing exception path.
file(READ "${source_dir}/ASTree.cpp" ast)
if(NOT ast MATCHES "nxscriptpp_checked_block_top")
    string(REPLACE "blocks.top()" "nxscriptpp_checked_block_top(blocks)" ast "${ast}")
    string(REPLACE "blocks.pop()" "nxscriptpp_checked_block_pop(blocks)" ast "${ast}")
    set(helpers [=[
// Checked AST block operations: reconstruction failure selects the fallback.
static PycRef<ASTBlock>& nxscriptpp_checked_block_top(std::stack<PycRef<ASTBlock>>& frames)
{
    if (frames.empty())
        throw std::runtime_error("pycdc AST block stack is empty");
    return frames.top();
}
static void nxscriptpp_checked_block_pop(std::stack<PycRef<ASTBlock>>& frames)
{
    if (frames.empty())
        throw std::runtime_error("pycdc AST block stack underflow");
    frames.pop();
}

]=])
    string(FIND "${ast}" "PycRef<ASTNode> BuildFromCode(" location)
    if(location EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc BuildFromCode shape changed")
    endif()
    string(REPLACE "PycRef<ASTNode> BuildFromCode(" "${helpers}PycRef<ASTNode> BuildFromCode(" ast "${ast}")
    file(WRITE "${source_dir}/ASTree.cpp" "${ast}")
endif()
