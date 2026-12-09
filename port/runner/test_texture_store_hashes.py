"""Preserve strict hashcmp verdicts separately for each match and its active play.

The current versus logger reuses epoch zero in a second match. Comparing the
whole session alone loses those samples because hashcmp keeps the first key.
This report never changes the raw verdict or treats an RNG difference as a pass.
"""
import argparse
import importlib.util
import json
from pathlib import Path
import subprocess
import sys

NAMES = ('host', 'guest', 'third', 'fourth')
START = '[lb_coop_cpu] versus start:'
END = '[lb_coop_four] 2v2 match over:'


def analyze(project, out):
    tool = project / 'scripts/hashcmp.py'
    spec = importlib.util.spec_from_file_location('texture_hashcmp', tool)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    chunks = {}
    for name in NAMES:
        text = (out / (name + '.log')).read_text(encoding='utf-8', errors='replace')
        chunks[name] = text.split(START)[1:]
    counts = {name: len(value) for name, value in chunks.items()}
    if not min(counts.values()) or len(set(counts.values())) != 1:
        raise RuntimeError('Missing or inconsistent match starts: ' + str(counts))
    dest = out / 'matches'
    dest.mkdir(exist_ok=True)
    report = []
    for index in range(counts['host']):
        full, active = [], []
        for name in NAMES:
            text = START + chunks[name][index]
            if END not in text:
                raise RuntimeError('Missing match-over marker: ' + name)
            for mode, body, paths in (('full', text, full),
                                      ('active', text.split(END)[0], active)):
                path = dest / f'match{index + 1}-{mode}-{name}.log'
                path.write_text(body, encoding='utf-8')
                paths.append(path)
        row = dict(match=index + 1)
        for mode, paths in (('active', active), ('full', full)):
            result = subprocess.run([sys.executable, str(tool), *map(str, paths)],
                                    capture_output=True, text=True)
            (dest / f'match{index + 1}-{mode}-hashcmp.txt').write_text(
                result.stdout + result.stderr, encoding='utf-8')
            samples = [module.load(path) for path in paths]
            comparisons = []
            for name, other in zip(NAMES[1:], samples[1:]):
                base = samples[0]
                keys = sorted(base.keys() & other.keys())
                bad = [key for key in keys if base[key]['all'] != other[key]['all']]
                first = bad[0] if bad else None
                fields = ('ents', 'teams', 'ai', 'obj', 'lcg', 'sim')
                comparisons.append(dict(copy=name, samples=len(keys),
                    ticks=[keys[0][1], keys[-1][1]] if keys else [],
                    first_difference=list(first) if first else None,
                    differing_samples={s: sum(base[k][s] != other[k][s] for k in keys) for s in fields},
                    first_values={s: [base[first][s], other[first][s]] for s in fields
                                  if first and base[first][s] != other[first][s]}))
            row[mode] = dict(exit=result.returncode, comparisons=comparisons)
        report.append(row)
    (out / 'match-hash-summary.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('evidence', type=Path)
    args = parser.parse_args()
    project = Path(__file__).resolve().parents[2].parent.parent
    result = analyze(project, args.evidence.resolve())
    print(json.dumps(result, indent=2))
    sys.exit(max(row[mode]['exit'] for row in result for mode in ('active', 'full')))
