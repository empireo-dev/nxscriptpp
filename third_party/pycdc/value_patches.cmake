# Changes apply only to the pinned extracted pycdc source tree.
function(nxscriptpp_value_replace label before after)
    string(FIND "${patch_source}" "${after}" done)
    if(done EQUAL -1)
        string(FIND "${patch_source}" "${before}" location)
        if(location EQUAL -1)
            message(FATAL_ERROR "Pinned pycdc source changed: value ${label}")
        endif()
        string(REPLACE "${before}" "${after}" patch_source "${patch_source}")
        set(patch_source "${patch_source}" PARENT_SCOPE)
    endif()
endfunction()

file(READ "${source_dir}/FastStack.h" patch_source)
nxscriptpp_value_replace("FastStack.h 0"
[=[        }
    }

    bool empty() const
    {
        return m_ptr == -1;
]=]
[=[        }
    }

    int get_size() const { return m_ptr + 1; }

    bool empty() const
    {
        return m_ptr == -1;
]=])

file(WRITE "${source_dir}/FastStack.h" "${patch_source}")

file(READ "${source_dir}/ASTree.cpp" patch_source)
nxscriptpp_value_replace("ASTree.cpp 0"
[=[    bool else_pop = false;
    bool need_try = false;
    bool variable_annotations = false;
    std::vector<PycExceptionTableEntry> exception_entries;
    size_t next_exception_entry = 0;

]=]
[=[    bool else_pop = false;
    bool need_try = false;
    bool variable_annotations = false;
    struct ValueCondition {
        int end;
        int stack_base;
        PycRef<ASTNode> left;
        ASTBinary::BinOp operation;
    };
    std::vector<ValueCondition> value_conditions;
    std::vector<PycExceptionTableEntry> exception_entries;
    size_t next_exception_entry = 0;

]=])

nxscriptpp_value_replace("ASTree.cpp 1"
[=[                CheckIfExpr(stack, curblock);
            }
        }

        switch (opcode) {
        case Pyc::BINARY_OP_A:
]=]
[=[                CheckIfExpr(stack, curblock);
            }
        }

        // The join can follow a ternary; close its statement blocks first.
        while (!value_conditions.empty() && value_conditions.back().end == curpos) {
            const auto frame = value_conditions.back();
            value_conditions.pop_back();
            if (stack.get_size() != frame.stack_base + 1)
                throw std::runtime_error("invalid value condition stack");
            const auto right = StackPopTop(stack);
            stack.push(new ASTBinary(frame.left, right, frame.operation));
        }
        if (!value_conditions.empty() && value_conditions.back().end < curpos)
            throw std::runtime_error("missed value condition join");

        switch (opcode) {
        case Pyc::BINARY_OP_A:
]=])

nxscriptpp_value_replace("ASTree.cpp 2"
[=[        case Pyc::INSTRUMENTED_POP_JUMP_IF_FALSE_A:
        case Pyc::INSTRUMENTED_POP_JUMP_IF_TRUE_A:
            {
                PycRef<ASTNode> cond = stack.top();
                PycRef<ASTCondBlock> ifblk;
                int popped = ASTCondBlock::UNINITED;
]=]
[=[        case Pyc::INSTRUMENTED_POP_JUMP_IF_FALSE_A:
        case Pyc::INSTRUMENTED_POP_JUMP_IF_TRUE_A:
            {
                if (mod->majorVer() == 2 && mod->minorVer() == 7 &&
                    (opcode == Pyc::JUMP_IF_FALSE_OR_POP_A || opcode == Pyc::JUMP_IF_TRUE_OR_POP_A)) {
                    if (operand <= pos || operand >= code->code()->length())
                        throw std::runtime_error("invalid value condition target");
                    // Chained comparisons have a distinct stack-cleanup edge.
                    PycBuffer target(code->code()->value() + operand, code->code()->length() - operand);
                    int target_op, target_arg, target_pos = operand;
                    bc_next(target, mod, target_op, target_arg, target_pos);
                    if (target_op != Pyc::ROT_TWO) {
                        if (stack.empty())
                            throw std::runtime_error("missing value condition operand");
                        auto left = StackPopTop(stack);
                        // Mixed value expressions use a tested prefix, e.g. (a and b) or c.
                        while (curblock->size() == 0 && curblock->end() == pos &&
                               curblock->inited() == ASTCondBlock::PRE_POPPED &&
                               (curblock->blktype() == ASTBlock::BLK_IF || curblock->blktype() == ASTBlock::BLK_ELIF)) {
                            const auto prefix = curblock.cast<ASTCondBlock>();
                            const bool disjunction = opcode == Pyc::JUMP_IF_TRUE_OR_POP_A;
                            if (prefix->negative() == disjunction)
                                break;
                            if (stack_hist.empty() || stack_hist.top().get_size() != stack.get_size())
                                throw std::runtime_error("invalid mixed value condition stack");
                            left = new ASTBinary(prefix->cond(), left,
                                prefix->negative() ? ASTBinary::BIN_LOG_OR : ASTBinary::BIN_LOG_AND);
                            stack_hist.pop();
                            nxscriptpp_checked_block_pop(blocks);
                            curblock = nxscriptpp_checked_block_top(blocks);
                        }
                        if (!value_conditions.empty() && operand > value_conditions.back().end)
                            throw std::runtime_error("unsupported value condition nesting");
                        value_conditions.push_back({operand, stack.get_size(), left,
                            opcode == Pyc::JUMP_IF_FALSE_OR_POP_A ? ASTBinary::BIN_LOG_AND : ASTBinary::BIN_LOG_OR});
                        break;
                    }
                }
                PycRef<ASTNode> cond = stack.top();
                PycRef<ASTCondBlock> ifblk;
                int popped = ASTCondBlock::UNINITED;
]=])

nxscriptpp_value_replace("ASTree.cpp 3"
[=[                 && (curblock->end() == pos);
    }

    if (stack_hist.size()) {
        fputs("Warning: Stack history is not empty!\n", stderr);

]=]
[=[                 && (curblock->end() == pos);
    }

    if (!value_conditions.empty())
        throw std::runtime_error("unclosed value condition");

    if (stack_hist.size()) {
        fputs("Warning: Stack history is not empty!\n", stderr);

]=])

file(WRITE "${source_dir}/ASTree.cpp" "${patch_source}")

