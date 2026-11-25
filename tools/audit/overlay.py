#!/usr/bin/env python3
"""Combine a baseline with ordered failure-only reruns, retaining verified evidence."""
import argparse
import collections
import copy
import importlib.util
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('audit', ROOT/'tools/audit_decompilation.py')
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)
BACKENDS = ('pycdc', 'uncompyle6')
REJECTED = ('verification_rejected', 'compile_error', 'tool_error')
INCOMPLETE = ('memory_limit', 'timeout', 'process_crash')


def combine(baseline, reruns, output):
    manifest = json.loads((baseline/'manifest.json').read_text())
    samples = {Path(row['file']).name: row for row in manifest['sample']}
    states = {}
    transitions = []
    for run in [baseline, *reruns]:
        run_manifest = json.loads((run/'manifest.json').read_text())
        hashes = {Path(row['file']).name: row['sha256'] for row in run_manifest['sample']}
        counts = collections.Counter()
        seen = set()
        for line in (run/'results.jsonl').read_text().splitlines():
            row = json.loads(line)
            name = row['file']
            if name in seen or name not in samples or hashes[name] != samples[name]['sha256']:
                raise ValueError('duplicate, unknown or changed input: ' + name)
            seen.add(name)
            state = states.setdefault(name, dict(file=name, evidence={}, attempts=[], retried=False))
            before = state.get('accepted_by')
            if state['evidence'].get('pycdc', {}).get('outcome') == 'accepted' and row['pycdc'] in (*REJECTED, *INCOMPLETE):
                raise ValueError('previously verified pycdc input regressed: ' + name)
            for backend in BACKENDS:
                outcome = row[backend]
                if outcome == 'not_attempted':
                    continue
                evidence = dict(run=str(run), job=row.get('job'), outcome=outcome, message=row['message'])
                if outcome == 'accepted':
                    accepted_output = run/'out'/Path(name).with_suffix('.py')
                    if row['failed'] or not accepted_output.is_file():
                        raise ValueError('success lacks completed output: ' + name)
                    evidence['verification'] = next(v for a in reversed(row['attempts'])
                        for v in reversed(a['verifications']) if v['backend'] == backend and v['status'] == 0)
                    evidence['output'] = str(accepted_output)
                elif state['evidence'].get(backend, {}).get('outcome') == 'accepted':
                    raise ValueError('previously verified backend input regressed: ' + name)
                state['evidence'][backend] = evidence
            state['attempts'].extend(dict(copy.deepcopy(a), run=str(run)) for a in row['attempts'])
            state['retried'] |= row.get('retried', False)
            state['accepted_by'] = next((b for b in BACKENDS
                if state['evidence'].get(b, {}).get('outcome') == 'accepted'), None)
            state['preparation_failed'] = row.get('preparation_failed', False)
            if state['preparation_failed']:
                state['preparation_message'] = row['message']
            counts[(before or 'unresolved') + ' -> ' + (state['accepted_by'] or 'unresolved')] += 1
        if seen != set(hashes):
            raise ValueError('run results do not cover its manifest: ' + str(run))
        if run == baseline and seen != set(samples):
            raise ValueError('incomplete baseline')
        transitions.append(dict(run=str(run), inputs=len(seen), routes=dict(counts)))

    output.mkdir(parents=True, exist_ok=False)
    rows = []
    for name, state in states.items():
        state['failed'] = state['accepted_by'] is None
        for backend in BACKENDS:
            state[backend] = state['evidence'].get(backend, {}).get('outcome', 'not_attempted')
        # Route counts describe which backend is needed now; older fallback proof
        # stays in evidence when a later pycdc patch replaces that output.
        if state['accepted_by'] == 'pycdc':
            state['uncompyle6'] = 'not_attempted'
        state['message'] = '' if not state['failed'] else next((state['evidence'][b]['message']
            for b in reversed(BACKENDS) if b in state['evidence']), state.get('preparation_message', 'preparation failed'))
        state['memory_limited'] = any(a.get('resource_failure') for a in state['attempts'])
        rows.append(state)
    groups = {
        'pycdc_failed': [r for r in rows if r['pycdc'] not in ('accepted', 'not_attempted')],
        'pycdc_only_failed': [r for r in rows if r['pycdc'] not in ('accepted', 'not_attempted') and r['accepted_by'] == 'uncompyle6'],
        'both_failed': [r for r in rows if r['failed'] and all(r[b] in REJECTED for b in BACKENDS)],
        'incomplete': [r for r in rows if r['failed'] and (r['memory_limited'] or any(r[b] in INCOMPLETE for b in BACKENDS)
            or (not r['preparation_failed'] and all(r[b] == 'not_attempted' for b in BACKENDS)))],
        'unresolved': [r for r in rows if r['failed']],
    }
    summary = dict(inputs=len(rows), accepted=sum(not r['failed'] for r in rows), failed=sum(r['failed'] for r in rows),
        pycdc=dict(collections.Counter(r['pycdc'] for r in rows)),
        uncompyle6=dict(collections.Counter(r['uncompyle6'] for r in rows)), transitions=transitions,
        successful_tiers={b: [sum(r['accepted_by'] == b and r['evidence'][b]['verification']['tier'] == tier
            for r in rows) for tier in (1, 2, 3)] for b in BACKENDS},
        failure_sets={key: len(value) for key, value in groups.items()})
    (output/'results.jsonl').write_text(''.join(json.dumps(r)+'\n' for r in rows))
    audit.write_json(output/'summary.json', summary)
    (output/'failure_sets').mkdir()
    cached = {Path(r['file']).name: r for r in json.loads((baseline/'failure_sets/pycdc_failed.json').read_text())['sample']}
    for key, group in groups.items():
        selected = []
        for row in group:
            source = dict(cached.get(row['file'], samples[row['file']]))
            source['baseline'] = {k: row[k] for k in ('pycdc', 'uncompyle6', 'accepted_by', 'message')}
            selected.append(source)
        audit.write_json(output/'failure_sets'/(key+'.json'), dict(selection=key, sample=selected,
            composite=True, baseline=str(baseline), reruns=[str(r) for r in reruns]))
    print(json.dumps(summary, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', type=Path, required=True)
    parser.add_argument('--reruns', type=Path, nargs='+', required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    combine(args.baseline.resolve(), [r.resolve() for r in args.reruns], args.output.resolve())
