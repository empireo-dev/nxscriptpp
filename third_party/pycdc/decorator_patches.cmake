# Preserve Python 2.7 decorated class definitions in the output AST.
file(READ "${source_dir}/ASTree.cpp" ast)
if(NOT ast MATCHES "nxscriptpp: decorated class declarations")
    set(before [=[            PycRef<ASTNode> dest = node.cast<ASTStore>()->dest();]=])
    set(after [=[            PycRef<ASTNode> dest = node.cast<ASTStore>()->dest();
            // nxscriptpp: decorated class declarations retain the class expression in a
            // chain of one-argument calls. Print declarations rather than a
            // class AST in expression position (which is not valid Python).
            if (mod->majorVer() == 2 && mod->minorVer() == 7 &&
                src.type() == ASTNode::NODE_CALL && dest.type() == ASTNode::NODE_NAME) {
                std::vector<PycRef<ASTNode>> decorators;
                auto declaration = src;
                while (declaration.type() == ASTNode::NODE_CALL) {
                    auto call = declaration.cast<ASTCall>();
                    if (call->pparams().size() != 1 || !call->kwparams().empty() || call->hasVar() || call->hasKW())
                        break;
                    decorators.push_back(call->func());
                    declaration = call->pparams().front();
                }
                if (declaration.type() == ASTNode::NODE_CLASS) {
                    auto name = declaration.cast<ASTClass>()->name();
                    if (name.type() == ASTNode::NODE_OBJECT &&
                        name.cast<ASTObject>()->object().cast<PycString>()->strValue() == dest.cast<ASTName>()->name()->strValue()) {
                        for (const auto& decorator : decorators) {
                            pyc_output << "\n";
                            start_line(cur_indent, pyc_output);
                            pyc_output << "@";
                            print_src(decorator, mod, pyc_output);
                        }
                        print_src(new ASTStore(declaration, dest), mod, pyc_output);
                        break;
                    }
                }
            }
]=])
    string(FIND "${ast}" "${before}" location)
    if(location EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc class store shape changed")
    endif()
    string(REPLACE "${before}" "${after}" ast "${ast}")
    file(WRITE "${source_dir}/ASTree.cpp" "${ast}")
endif()
