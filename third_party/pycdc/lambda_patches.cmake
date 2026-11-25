# Changes apply only to the pinned extracted pycdc source tree.
function(nxscriptpp_lambda_replace label before after)
    string(FIND "${patch_source}" "${after}" done)
    if(done EQUAL -1)
        string(FIND "${patch_source}" "${before}" location)
        if(location EQUAL -1)
            message(FATAL_ERROR "Pinned pycdc source changed: lambda ${label}")
        endif()
        string(REPLACE "${before}" "${after}" patch_source "${patch_source}")
        set(patch_source "${patch_source}" PARENT_SCOPE)
    endif()
endfunction()

file(READ "${source_dir}/ASTree.cpp" patch_source)
nxscriptpp_lambda_replace("ASTree.cpp 0"
[=[            PycRef<ASTObject> retObj = ret->value().try_cast<ASTObject>();
            if (ret->value() == NULL || ret->value().type() == ASTNode::NODE_LOCALS ||
                    (retObj && retObj->object().type() == PycObject::TYPE_NONE)) {
                clean->removeLast();  // Always an extraneous return statement
            }
        }
    }
]=]
[=[            PycRef<ASTObject> retObj = ret->value().try_cast<ASTObject>();
            if (ret->value() == NULL || ret->value().type() == ASTNode::NODE_LOCALS ||
                    (retObj && retObj->object().type() == PycObject::TYPE_NONE)) {
                const bool lambda_none = mod->majorVer() == 2 && mod->minorVer() == 7 &&
                    code->name()->isEqual("<lambda>") && clean->nodes().size() == 1 &&
                    ret->rettype() == ASTReturn::RETURN &&
                    (ret->value() == NULL || (retObj && retObj->object().type() == PycObject::TYPE_NONE));
                if (!lambda_none)
                    clean->removeLast();  // Implicit function return, but a lambda needs its value.
            }
        }
    }
]=])

file(WRITE "${source_dir}/ASTree.cpp" "${patch_source}")

