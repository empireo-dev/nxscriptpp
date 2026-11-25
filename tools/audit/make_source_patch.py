#!/usr/bin/env python3
"""Emit idempotent CMake replacements from reviewed before/after source trees."""
import argparse
import difflib
from pathlib import Path


def generate(base, patched, files, name):
    result = '''# Changes apply only to the pinned extracted pycdc source tree.
function(nxscriptpp_NAME_replace label before after)
    string(FIND "${patch_source}" "${after}" done)
    if(done EQUAL -1)
        string(FIND "${patch_source}" "${before}" location)
        if(location EQUAL -1)
            message(FATAL_ERROR "Pinned pycdc source changed: NAME ${label}")
        endif()
        string(REPLACE "${before}" "${after}" patch_source "${patch_source}")
        set(patch_source "${patch_source}" PARENT_SCOPE)
    endif()
endfunction()

'''.replace('NAME', name)
    for filename in files:
        before = (base/filename).read_text().splitlines(True)
        after = (patched/filename).read_text().splitlines(True)
        groups = list(difflib.SequenceMatcher(None, before, after, autojunk=False).get_grouped_opcodes(3))
        if not groups: continue
        result += 'file(READ "${source_dir}/'+filename+'" patch_source)\n'
        for index, group in enumerate(groups):
            old = ''.join(before[group[0][1]:group[-1][2]])
            new = ''.join(after[group[0][3]:group[-1][4]])
            result += 'nxscriptpp_'+name+'_replace("'+filename+' '+str(index)+'"\n[=['+old+']=]\n[=['+new+']=])\n\n'
        result += 'file(WRITE "${source_dir}/'+filename+'" "${patch_source}")\n\n'
    return result


if __name__ == '__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base', type=Path, required=True);p.add_argument('--patched', type=Path, required=True)
    p.add_argument('--files', nargs='+', required=True);p.add_argument('--name', required=True)
    p.add_argument('--output', type=Path, required=True)
    a=p.parse_args();a.output.write_text(generate(a.base,a.patched,a.files,a.name))
