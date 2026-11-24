# Do not discard the first real opcode after a returning branch.
file(READ "${source_dir}/ASTree.cpp" ast)
if(NOT ast MATCHES "nxscriptpp: preserve alternate-branch instruction")
    string(FIND "${ast}" "        case Pyc::RETURN_VALUE:" begin)
    string(FIND "${ast}" "        case Pyc::RETURN_CONST_A:" end)
    if(begin EQUAL -1 OR end EQUAL -1 OR end LESS begin)
        message(FATAL_ERROR "Pinned pycdc return case changed")
    endif()
    math(EXPR length "${end} - ${begin}")
    string(SUBSTRING "${ast}" ${begin} ${length} part)
    set(before [=[                    bc_next(source, mod, opcode, operand, pos);]=])
    set(after [=[                    // nxscriptpp: preserve alternate-branch instruction.
                    if (mod->majorVer() == 2 && mod->minorVer() == 7) {
                        if (!source.atEof()) {
                            auto lookahead = source;
                            int next_opcode, next_operand, next_pos = pos;
                            bc_next(lookahead, mod, next_opcode, next_operand, next_pos);
                            if (next_opcode == Pyc::JUMP_FORWARD_A ||
                                (next_opcode == Pyc::JUMP_ABSOLUTE_A && next_operand >= next_pos))
                                bc_next(source, mod, opcode, operand, pos);
                        }
                    } else {
                        bc_next(source, mod, opcode, operand, pos);
                    }]=])
    string(FIND "${part}" "${before}" location)
    if(location EQUAL -1)
        message(FATAL_ERROR "Pinned pycdc return lookahead changed")
    endif()
    string(REPLACE "${before}" "${after}" replacement "${part}")
    string(REPLACE "${part}" "${replacement}" ast "${ast}")
    file(WRITE "${source_dir}/ASTree.cpp" "${ast}")
endif()
