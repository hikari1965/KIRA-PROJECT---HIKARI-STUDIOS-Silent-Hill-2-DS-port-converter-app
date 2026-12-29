"""libs.py ENV_LIB PYTHON_DIR : copies only the libraries that Python's modules really load (otool), one file each. GPL-3.0-or-later"""
import os, re, shutil, subprocess, sys
S, D = sys.argv[1:3]; need = set(); seen = {}; todo = [D + '/bin/python3.12'] + [os.path.join(p, f) for p, _, fs in os.walk(D + '/lib') for f in fs if f.endswith(('.so', '.dylib'))]
while todo:
    for l in subprocess.run(['otool', '-L', todo.pop()], stdout=-1, text=True).stdout.split('\n')[1:]:
        m = re.match(r'\s+@(?:rpath|loader_path|executable_path)/(?:.*/)?([^/ ]+\.dylib)', l)
        if m and m.group(1) not in need and os.path.exists(S + '/' + m.group(1)): need.add(m.group(1)); r = os.path.realpath(S + '/' + m.group(1)); o = '%s/lib/%s' % (D, m.group(1)); os.symlink(seen[r], o) if r in seen else shutil.copy(r, o); seen.setdefault(r, m.group(1)); todo.append('%s/lib/%s' % (D, m.group(1)))
print(len(need), 'libraries:', ' '.join(sorted(need)))
