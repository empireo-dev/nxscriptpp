#!/usr/bin/env python3
"""Recover verified audit successes and merge disjoint audit shards."""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('audit', ROOT/'tools/audit_decompilation.py')
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)


def recover(old, output):
    output.mkdir(parents=True, exist_ok=False)
    (output/'in').mkdir()
    (output/'out').mkdir()
    manifest = json.loads((old/'manifest.json').read_text())
    samples = {Path(row['file']).name: row for row in manifest['sample']}
    lines = (old/'stdout.txt').read_text().splitlines()
    jobs = {int(p[1]): p[2] for p in (line.split('\t') for line in lines) if p[0] == 'JOB'}
    ended, verified = {}, set()
    log = (old/'stderr.txt').read_text().splitlines()
    for line in log:
        m = re.search(r'AUDIT END (\d+) ([01])', line)
        if m: ended[int(m[1])] = bool(int(m[2]))
        m = re.search(r'AUDIT VERIFY (\d+) 0 ', line)
        if m: verified.add(int(m[1]))
    keep = {j for j, failed in ended.items() if not failed and j in verified
            and (old/'out'/Path(jobs[j]).with_suffix('.py')).is_file()}
    selected = []
    for job in sorted(keep):
        name = Path(jobs[job]).with_suffix('.enc').name
        selected.append(samples[name])
        os.link(old/'in'/jobs[job], output/'in'/jobs[job])
        outname = Path(jobs[job]).with_suffix('.py')
        os.link(old/'out'/outname, output/'out'/outname)
    audit.write_json(output/'manifest.json', dict(sample=selected, recovered_from=str(old)))
    (output/'prepared.tsv').write_text((old/'prepared.tsv').read_text())
    (output/'stdout.txt').write_text(''.join('JOB\t%d\t%s\nFINAL\t%d\t0\t\n' % (j,jobs[j],j) for j in sorted(keep)))
    (output/'stderr.txt').write_text(''.join(line+'\n' for line in log
        if (m := re.search(r'AUDIT \w+ (\d+) ', line)) and int(m[1]) in keep))
    audit.write_json(output/'run.json', dict(returncode=0, backend='pipeline', workers=6,
        timeout_attempts=[], memory_limit_events=[], interrupted=True,
        recovered_verified_successes_only=True, source_run=str(old)))
    audit.collect(output)
    kept_names = {Path(row['file']).name for row in selected}
    embedded = {p[1]: p[2] for p in (line.split('\t',2) for line in (old/'prepared.tsv').read_text().splitlines()) if p[0]=='PREP'}
    remaining = []
    for row in manifest['sample']:
        name = Path(row['file']).name
        if name in kept_names: continue
        row = dict(row)
        cached = old/'in'/Path(name).with_suffix('.pyc')
        if cached.is_file(): row.update(prepared_file=str(cached), prepared_sha256=audit.digest(cached), embedded_path=embedded[name])
        remaining.append(row)
    audit.write_json(output/'resume_manifest.json', dict(sample=remaining, interrupted_run=str(old)))
    print('RECOVERED',len(selected),'verified successes; RESUME',len(remaining),flush=True)


def subset(run, excluded, output):
    output.mkdir(parents=True, exist_ok=False)
    (output/'in').mkdir(); (output/'out').mkdir()
    manifest = json.loads((run/'manifest.json').read_text())
    manifest['sample'] = [r for r in manifest['sample'] if Path(r['file']).name not in excluded]
    rows = [json.loads(line) for line in (run/'results.jsonl').read_text().splitlines()]
    rows = [r for r in rows if r['file'] not in excluded]
    keep = {r['job'] for r in rows if 'job' in r}
    names = {r['file'] for r in rows}
    audit.write_json(output/'manifest.json', manifest)
    lines = []
    for line in (run/'stdout.txt').read_text().splitlines():
        parts = line.split('\t')
        if parts[0] in ('JOB','FINAL','RETRY') and int(parts[1]) in keep: lines.append(line+'\n')
    (output/'stdout.txt').write_text(''.join(lines))
    (output/'stderr.txt').write_text(''.join(line+'\n' for line in (run/'stderr.txt').read_text().splitlines()
        if (m := re.search(r'AUDIT \w+ (\d+) ', line)) and int(m[1]) in keep))
    (output/'prepared.tsv').write_text(''.join(line+'\n' for line in (run/'prepared.tsv').read_text().splitlines()
        if line.split('\t')[1] in names))
    for row in rows:
        name=Path(row['file'])
        if (run/'in'/name.with_suffix('.pyc')).is_file(): os.link(run/'in'/name.with_suffix('.pyc'),output/'in'/name.with_suffix('.pyc'))
        if not row['failed']: os.link(run/'out'/name.with_suffix('.py'),output/'out'/name.with_suffix('.py'))
    info=json.loads((run/'run.json').read_text());info['subset_of']=str(run)
    for key in ('timeout_attempts','memory_limit_events'):info[key]=[e for e in info.get(key,[]) if e['job'] in keep]
    audit.write_json(output/'run.json',info)
    audit.collect(output)


def merge(manifest_path, runs, output):
    output.mkdir(parents=True, exist_ok=False)
    (output/'in').mkdir()
    (output/'out').mkdir()
    manifest = json.loads(manifest_path.read_text())
    expected = {Path(row['file']).name for row in manifest['sample']}
    seen, stdout, stderr, prepared = set(), [], [], []
    metadata, memory, timeouts = [], [], []
    offset = 0
    for run in runs:
        rows = list(map(json.loads, (run/'results.jsonl').read_text().splitlines()))
        keep = {row['job'] for row in rows if 'job' in row}
        info = json.loads((run/'run.json').read_text());metadata.append(dict(path=str(run), **info))
        for line in (run/'stdout.txt').read_text().splitlines():
            p = line.split('\t')
            if p[0] in ('JOB','FINAL','RETRY') and int(p[1]) in keep:
                p[1] = str(int(p[1])+offset);stdout.append('\t'.join(p)+'\n')
        for line in (run/'stderr.txt').read_text().splitlines():
            m = re.search(r'AUDIT \w+ (\d+) ',line)
            if m and int(m[1]) in keep:
                stderr.append(line[:m.start(1)]+str(int(m[1])+offset)+line[m.end(1):]+'\n')
        selected_names = {row['file'] for row in rows}
        if seen & selected_names: raise ValueError('audit shards overlap')
        seen.update(selected_names)
        for line in (run/'prepared.tsv').read_text().splitlines():
            if line.split('\t')[1] in selected_names: prepared.append(line+'\n')
        for row in rows:
            name = Path(row['file'])
            if (run/'in'/name.with_suffix('.pyc')).is_file():os.link(run/'in'/name.with_suffix('.pyc'),output/'in'/name.with_suffix('.pyc'))
            if not row['failed']:os.link(run/'out'/name.with_suffix('.py'),output/'out'/name.with_suffix('.py'))
        timeouts += [dict(e, job=e['job']+offset) for e in info.get('timeout_attempts', [])]
        memory += [dict(e, job=e['job']+offset) for e in info.get('memory_limit_events', [])]
        offset += max(keep, default=-1)+1
    if seen != expected:raise ValueError('merged shards do not cover the original sample')
    audit.write_json(output/'manifest.json',manifest)
    (output/'stdout.txt').write_text(''.join(stdout));(output/'stderr.txt').write_text(''.join(stderr));(output/'prepared.tsv').write_text(''.join(prepared))
    audit.write_json(output/'run.json',dict(returncode=0,backend='pipeline',shards=metadata,
        timeout_attempts=timeouts,memory_limit_events=memory,interruption_recovered=True))
    audit.collect(output)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);sub=p.add_subparsers(dest='command',required=True)
    x=sub.add_parser('recover');x.add_argument('--from-work',type=Path,required=True);x.add_argument('--output',type=Path,required=True)
    x=sub.add_parser('merge');x.add_argument('--manifest',type=Path,required=True);x.add_argument('--runs',type=Path,nargs='+',required=True);x.add_argument('--output',type=Path,required=True)
    a=p.parse_args()
    if a.command=='recover':recover(a.from_work.resolve(),a.output.resolve())
    else:merge(a.manifest.resolve(),[r.resolve() for r in a.runs],a.output.resolve())
