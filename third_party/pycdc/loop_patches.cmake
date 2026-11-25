# Changes apply only to the pinned extracted pycdc source tree.
function(nxscriptpp_loop_replace label before after)
    string(FIND "${patch_source}" "${after}" done)
    if(done EQUAL -1)
        string(FIND "${patch_source}" "${before}" location)
        if(location EQUAL -1)
            message(FATAL_ERROR "Pinned pycdc source changed: loop ${label}")
        endif()
        string(REPLACE "${before}" "${after}" patch_source "${patch_source}")
        set(patch_source "${patch_source}" PARENT_SCOPE)
    endif()
endfunction()

file(READ "${source_dir}/ASTree.cpp" patch_source)
nxscriptpp_loop_replace("ASTree.cpp 0"
[=[                }

                if (curblock->nodes().size() &&
                        curblock->nodes().back().type() == ASTNode::NODE_KEYWORD) {
                    curblock->removeLast();
                }

]=]
[=[                }

                if (curblock->nodes().size() &&
                        curblock->nodes().back().type() == ASTNode::NODE_KEYWORD &&
                        !(mod->majorVer() == 2 && mod->minorVer() == 7 &&
                          curblock->nodes().back().cast<ASTKeyword>()->key() == ASTKeyword::KW_BREAK)) {
                    curblock->removeLast();
                }

]=])

file(WRITE "${source_dir}/ASTree.cpp" "${patch_source}")

