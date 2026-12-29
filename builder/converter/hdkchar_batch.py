#!/usr/bin/env python3
"""HDK batch character + cutscene converter: every .mdl of YOUR install -> .hka, and every cutscene .anm
paired with its model -> a .hka with that clip. GPL-3.0-or-later. Runs jobs in parallel; writes PROGRESS.
  python3 hdkchar_batch.py --game INSTALL --out DIR [--jobs 20] [--max-tris 700] [--fps 10] [--dry]
Output: DIR/actor/<who>_<model>.hka and DIR/actor/cut_<cutscene>_<model>.hka, DIR/batch.json (result list)."""
import argparse, glob, json, os, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor
HERE = os.path.dirname(os.path.abspath(__file__))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', required=True); ap.add_argument('--out', required=True)
    ap.add_argument('--jobs', type=int, default=20); ap.add_argument('--max-tris', type=int, default=700)
    ap.add_argument('--fps', type=int, default=10); ap.add_argument('--dry', action='store_true')
    ap.add_argument('--timeout', type=int, default=900)
    a = ap.parse_args()
    data = os.path.join(a.game, 'data'); act = os.path.join(a.out, 'actor'); os.makedirs(act, exist_ok=True)
    models = {}                                   # stem -> rel path
    jobs = []
    for p in sorted(glob.glob(data + '/chr*/*/*.mdl')):
        rel = os.path.relpath(p, data); who = rel.split('/')[1]; stem = os.path.basename(p)[:-4]
        models.setdefault(stem, rel)
        jobs.append((f'{who}_{stem}', ['--model', rel, '--bind-idle']))
    for d in sorted(glob.glob(data + '/demo*/*/')):
        cut = os.path.basename(d.rstrip('/'))
        for an in sorted(glob.glob(d + '*.anm')):
            stem = os.path.basename(an)[:-4]
            if stem in models:
                jobs.append((f'cut_{cut}_{stem}', ['--model', models[stem], '--clips', os.path.relpath(an, data), '--names', cut[:11]]))
    print(f'{len(jobs)} jobs', flush=True)
    if a.dry:
        for n, x in jobs[:15]: print(' ', n, x)
        return
    res = []; t0 = time.time(); done = [0]
    prog = os.path.join(a.out, 'PROGRESS')
    def run(j):
        n, args = j; o = os.path.join(act, n + '.hka'); r = {'name': n}
        if os.path.exists(o) and os.path.getsize(o) > 8: r['status'] = 'skip'
        else:
            try:
                for mt in (a.max_tris, a.max_tris // 2, a.max_tris // 4, a.max_tris // 8):      # too many tris after the per-part minimum: retry smaller
                    p = subprocess.run([sys.executable, os.path.join(HERE, 'hdkchar_sh2.py'), 'convert', '--game', a.game] + args +
                                       ['--out', o, '--max-tris', str(mt), '--fps', str(a.fps)],
                                       capture_output=True, text=True, timeout=a.timeout)
                    r['status'] = 'ok' if p.returncode == 0 and os.path.exists(o) else 'FAIL'
                    r['log'] = (p.stdout + p.stderr).strip().splitlines()[-2:]; r['max_tris'] = mt
                    if r['status'] == 'ok' or 'triangles >' not in ' '.join(r['log']): break
            except subprocess.TimeoutExpired: r['status'] = 'TIMEOUT'
        r['bytes'] = os.path.getsize(o) if os.path.exists(o) else 0
        done[0] += 1; open(prog, 'w').write(f'{done[0]} {len(jobs)} characters\n'); return r
    with ThreadPoolExecutor(a.jobs) as ex: res = list(ex.map(run, jobs))
    json.dump(res, open(os.path.join(a.out, 'batch.json'), 'w'), indent=1)
    c = {}
    for r in res: c[r['status']] = c.get(r['status'], 0) + 1
    print(c, f'{time.time()-t0:.0f}s', sum(r['bytes'] for r in res) // 1024, 'KB total', flush=True)
if __name__ == '__main__': main()
