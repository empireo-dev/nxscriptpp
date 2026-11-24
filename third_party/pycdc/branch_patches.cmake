# Python 2.7: distinguish short-circuit conditions from nested branch chains,
# and retain the common exit while constructing terminal elif/else arms.
# Patches apply only to extracted sources, after the other embedding repairs.
function(nxscriptpp_branch_replace label before after)
    string(FIND "${branch_source}" "${after}" patched)
    if(patched EQUAL -1)
        string(FIND "${branch_source}" "${before}" location)
        if(location EQUAL -1)
            message(FATAL_ERROR "Pinned pycdc branch source changed: ${label}")
        endif()
        string(REPLACE "${before}" "${after}" branch_source "${branch_source}")
        set(branch_source "${branch_source}" PARENT_SCOPE)
    endif()
endfunction()

file(READ "${source_dir}/ASTNode.h" branch_source)
nxscriptpp_branch_replace("ASTNode.h 0"
[=[
    PycRef<ASTNode> cond() const { return m_cond; }
    bool negative() const { return m_negative; }

private:
    PycRef<ASTNode> m_cond;
    bool m_negative;
};


]=]
[=[
    PycRef<ASTNode> cond() const { return m_cond; }
    bool negative() const { return m_negative; }
    int get_join() const { return _join; }
    void set_join(int join) { _join = join; }

private:
    PycRef<ASTNode> m_cond;
    bool m_negative;
    // Common exit of an elif chain, distinct from the next false branch.
    int _join = 0;
};


]=])

file(WRITE "${source_dir}/ASTNode.h" "${branch_source}")

file(READ "${source_dir}/ASTree.cpp" branch_source)
nxscriptpp_branch_replace("ASTree.cpp 0"
[=[    if (frames.empty())
        throw std::runtime_error("pycdc AST block stack underflow");
    frames.pop();
}

PycRef<ASTNode> BuildFromCode(PycRef<PycCode> code, PycModule* mod)
]=]
[=[    if (frames.empty())
        throw std::runtime_error("pycdc AST block stack underflow");
    frames.pop();
}

// Python 2.7 can thread a condition directly to a continue/forward jump's
// destination instead of the jump instruction at the start of the body.
static bool nxscriptpp_branch_reaches_body(PycBuffer source, PycModule* mod,
                                           int pos, int target)
{
    if (target == pos)
        return true;
    if (source.atEof())
        return false;
    int opcode, operand;
    bc_next(source, mod, opcode, operand, pos);
    return (opcode == Pyc::JUMP_ABSOLUTE_A && operand == target) ||
           (opcode == Pyc::JUMP_FORWARD_A && int64_t(pos) + operand == target);
}

PycRef<ASTNode> BuildFromCode(PycRef<PycCode> code, PycModule* mod)
]=])

nxscriptpp_branch_replace("ASTree.cpp 1"
[=[                } else if (curblock->blktype() == ASTBlock::BLK_ELSE
                           && curblock->size() == 0) {
                    /* Collapse into elif statement */
                    nxscriptpp_checked_block_pop(blocks);
                    stack = stack_hist.top();
                    stack_hist.pop();
                    ifblk = new ASTCondBlock(ASTBlock::BLK_ELIF, offs, cond, neg);
                } else if (curblock->size() == 0 && !curblock->inited()
                           && curblock->blktype() == ASTBlock::BLK_WHILE) {
                    /* The condition for a while loop */
]=]
[=[                } else if (curblock->blktype() == ASTBlock::BLK_ELSE
                           && curblock->size() == 0) {
                    /* Collapse into elif statement */
                    // Keep the common join when else is collapsed into elif.
                    const int join = curblock->end();
                    nxscriptpp_checked_block_pop(blocks);
                    stack = stack_hist.top();
                    stack_hist.pop();
                    ifblk = new ASTCondBlock(ASTBlock::BLK_ELIF, offs, cond, neg);
                    if (mod->majorVer() == 2 && mod->minorVer() == 7)
                        ifblk->set_join(join);
                } else if (curblock->size() == 0 && !curblock->inited()
                           && curblock->blktype() == ASTBlock::BLK_WHILE) {
                    /* The condition for a while loop */
]=])

nxscriptpp_branch_replace("ASTree.cpp 2"
[=[                    /* We don't store the stack for loops! Pop it! */
                    stack_hist.pop();
                } else if (curblock->size() == 0 && curblock->end() <= offs
                           && (curblock->blktype() == ASTBlock::BLK_IF
                           || curblock->blktype() == ASTBlock::BLK_ELIF
                           || curblock->blktype() == ASTBlock::BLK_WHILE)) {
]=]
[=[                    /* We don't store the stack for loops! Pop it! */
                    stack_hist.pop();
                } else if (curblock->size() == 0 && curblock->end() <= offs
                           // Only combine tested conditions when their actual edges meet.
                           && (!(mod->majorVer() == 2 && mod->minorVer() == 7 &&
                                 popped == ASTCondBlock::PRE_POPPED &&
                                 curblock->inited() == ASTCondBlock::PRE_POPPED) ||
                               curblock->end() == offs ||
                               nxscriptpp_branch_reaches_body(source, mod, pos, curblock->end()))
                           && (curblock->blktype() == ASTBlock::BLK_IF
                           || curblock->blktype() == ASTBlock::BLK_ELIF
                           || curblock->blktype() == ASTBlock::BLK_WHILE)) {
]=])

nxscriptpp_branch_replace("ASTree.cpp 3"
[=[                        stack_hist.push(s_top);
                    }

                    if (curblock->end() == offs
                            || (curblock->end() == curpos && !top->negative())) {
                        /* if blah and blah */
                        newcond = new ASTBinary(cond1, cond, ASTBinary::BIN_LOG_AND);
]=]
[=[                        stack_hist.push(s_top);
                    }

                    const bool tested_conditions = mod->majorVer() == 2 && mod->minorVer() == 7 &&
                        popped == ASTCondBlock::PRE_POPPED && top->inited() == ASTCondBlock::PRE_POPPED;
                    if (tested_conditions) {
                        const bool conjunction = top->end() == offs;
                        if (conjunction && top->negative() && neg) {
                            // Two true edges to the same target: retain not (a or b).
                            newcond = new ASTBinary(cond1, cond, ASTBinary::BIN_LOG_OR);
                        } else {
                            if (conjunction ? top->negative() : !top->negative())
                                cond1 = new ASTUnary(cond1, ASTUnary::UN_NOT);
                            if (neg)
                                cond = new ASTUnary(cond, ASTUnary::UN_NOT);
                            newcond = new ASTBinary(cond1, cond,
                                conjunction ? ASTBinary::BIN_LOG_AND : ASTBinary::BIN_LOG_OR);
                            neg = false;
                        }
                    } else if (curblock->end() == offs
                            || (curblock->end() == curpos && !top->negative())) {
                        /* if blah and blah */
                        newcond = new ASTBinary(cond1, cond, ASTBinary::BIN_LOG_AND);
]=])

nxscriptpp_branch_replace("ASTree.cpp 4"
[=[                        newcond = new ASTBinary(cond1, cond, ASTBinary::BIN_LOG_OR);
                    }
                    ifblk = new ASTCondBlock(top->blktype(), offs, newcond, neg);
                } else if (curblock->blktype() == ASTBlock::BLK_FOR
                            && curblock.cast<ASTIterBlock>()->isComprehension()
                            && mod->verCompare(2, 7) >= 0) {
]=]
[=[                        newcond = new ASTBinary(cond1, cond, ASTBinary::BIN_LOG_OR);
                    }
                    ifblk = new ASTCondBlock(top->blktype(), offs, newcond, neg);
                    ifblk->set_join(top->get_join());
                    // Fold a surrounding common-false edge, e.g. a and (b or c).
                    while (tested_conditions && !blocks.empty()) {
                        const auto parent = nxscriptpp_checked_block_top(blocks);
                        if (parent->size() != 0 || parent->end() != offs ||
                            parent->inited() != ASTCondBlock::PRE_POPPED ||
                            (parent->blktype() != ASTBlock::BLK_IF &&
                             parent->blktype() != ASTBlock::BLK_ELIF &&
                             parent->blktype() != ASTBlock::BLK_WHILE))
                            break;
                        const auto outer = parent.cast<ASTCondBlock>();
                        auto left = outer->cond();
                        if (outer->negative())
                            left = new ASTUnary(left, ASTUnary::UN_NOT);
                        if (neg) {
                            newcond = new ASTUnary(newcond, ASTUnary::UN_NOT);
                            neg = false;
                        }
                        newcond = new ASTBinary(left, newcond, ASTBinary::BIN_LOG_AND);
                        if (parent->blktype() == ASTBlock::BLK_WHILE) {
                            if (stack_hist.empty())
                                throw std::runtime_error("invalid loop condition stack history");
                            stack_hist.pop();
                        } else {
                            if (stack_hist.size() < 2)
                                throw std::runtime_error("invalid condition stack history");
                            const auto current = stack_hist.top();
                            stack_hist.pop();
                            stack_hist.pop();
                            stack_hist.push(current);
                        }
                        nxscriptpp_checked_block_pop(blocks);
                        ifblk = new ASTCondBlock(outer->blktype(), offs, newcond, false);
                        ifblk->set_join(outer->get_join());
                    }
                } else if (curblock->blktype() == ASTBlock::BLK_FOR
                            && curblock.cast<ASTIterBlock>()->isComprehension()
                            && mod->verCompare(2, 7) >= 0) {
]=])

nxscriptpp_branch_replace("ASTree.cpp 5"
[=[                stack.pop();
                curblock->append(new ASTReturn(value));

                if ((curblock->blktype() == ASTBlock::BLK_IF
                        || curblock->blktype() == ASTBlock::BLK_ELSE)
                        && stack_hist.size()
                        && (mod->verCompare(2, 6) >= 0)) {
]=]
[=[                stack.pop();
                curblock->append(new ASTReturn(value));

                // A terminal elif still has an alternate path before its join.
                if (mod->majorVer() == 2 && mod->minorVer() == 7 &&
                    curblock->blktype() == ASTBlock::BLK_ELIF &&
                    curblock->end() == pos &&
                    curblock.cast<ASTCondBlock>()->get_join() > pos && !stack_hist.empty()) {
                    const int join = curblock.cast<ASTCondBlock>()->get_join();
                    stack = stack_hist.top();
                    stack_hist.pop();
                    const auto branch = curblock;
                    nxscriptpp_checked_block_pop(blocks);
                    curblock = nxscriptpp_checked_block_top(blocks);
                    curblock->append(branch.cast<ASTNode>());
                    stack_hist.push(stack);
                    PycRef<ASTBlock> alternate = new ASTBlock(ASTBlock::BLK_ELSE, join);
                    alternate->init(ASTCondBlock::PRE_POPPED);
                    blocks.push(alternate);
                    curblock = alternate;
                } else if ((curblock->blktype() == ASTBlock::BLK_IF
                        || curblock->blktype() == ASTBlock::BLK_ELSE)
                        && stack_hist.size()
                        && (mod->verCompare(2, 6) >= 0)) {
]=])

file(WRITE "${source_dir}/ASTree.cpp" "${branch_source}")

