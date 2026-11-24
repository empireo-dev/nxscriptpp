from pathlib import Path
s=Path('/tmp/nx_allfix_summary.py').read_text().replace('/tmp/nx1000-allfix','/tmp/nx1000-pycdc-checked')
exec(compile(s,'summary','exec'))
out=Path('/tmp/nx1000-pycdc-checked')
old=[json.loads(l) for l in (root/'docs/benchmarks/verification-1000-allfix-2026-11-24/results.jsonl').read_text().splitlines()]
lookup={r['file']:r['outcome'] for r in old}
transition=collections.Counter(lookup[r['file']]+' -> '+r['outcome'] for r in rows)
summary=json.loads((out/'summary.json').read_text());summary['before_closure_transitions']=dict(transition)
(out/'summary.json').write_text(json.dumps(summary,indent=2))
print('BEFORE CLOSURE',dict(transition))
