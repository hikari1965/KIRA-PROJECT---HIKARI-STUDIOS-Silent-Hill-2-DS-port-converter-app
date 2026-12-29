#!/usr/bin/env python3
"""assemble.py GAME WORK : puts all converted files into the folder of the DS file (nitrofs) and makes the last tables. GPL-3.0-or-later"""
import glob, os, shutil, subprocess, sys
B = os.path.dirname(os.path.abspath(__file__)); T = B + '/tools/'; G, W = sys.argv[1:3]; D = G + '/data'; N = W + '/nitrofs'; P = W + '/pack'
for d in 'rooms actor movie audio script map pic font demo events sfx sheet ui props'.split(): os.makedirs(N + '/' + d, exist_ok=True)
def put(pat, to, least=1):
    g = [f for f in glob.glob(W + '/' + pat) if os.path.getsize(f)]
    if len(g) < least: sys.exit('%s: only %d of %d files' % (pat, len(g), least))
    for f in g:
        o = '%s/%s/%s' % (N, to, os.path.basename(f))
        if os.path.exists(o): os.remove(o)
        os.link(f, o)
def tool(t, *a):
    if subprocess.run([sys.executable, T + t, *map(str, a)]).returncode: sys.exit(t + ' failed')
want = [l.strip() for l in open(B + '/config/rooms.txt') if l.strip()]; out = {l.strip() for l in open(B + '/config/rooms_left_out.txt')}; put('packed/*.hdr', 'rooms', len([r for r in want if r not in out]))
R = sorted(f[:-4] for f in os.listdir(N + '/rooms') if f.endswith('.hdr')); open(N + '/rooms/rooms.txt', 'w').write('\n'.join(['er01'] + [r for r in R if r != 'er01']) + '\n')
tool('kira_tables.py', P + '/events', W + '/origins.json', N + '/rooms', N + '/rooms'); tool('kira_col.py', P, W + '/origins.json', N + '/rooms', N + '/col')
put('actor2/*.hka', 'actor', 84); put('actorG/*.hka', 'actor', 26); put('hi/*.hka', 'actor', 60); put('mid/*.hka', 'actor', 13); put('en/*.hka', 'actor', 12)
put('hds/*.hds', 'demo', 120); put('lgt/*.lgt', 'demo', 20); put('lgt/figlight.bin', 'events'); put('pack/demo/*.voc', 'demo')
put('movie/*.hkm', 'movie', 18); put('audio/*.hda', 'audio', 18); put('snd/voice/*.hda', 'audio', 111); put('snd/music/*.hda', 'audio', 40); put('snd/se.hsb', 'sfx'); put('pack/sound/bgm.bin', 'sfx')
put('stills/pic/*.pic', 'pic', 200); put('stills/sheet/*.hss', 'sheet', 17); put('pack/pic/overlay.dat', 'pic'); put('title/*.pic', 'pic'); put('title/*.mnu', 'pic', 4); put('title/title.lgo', 'pic'); put('intro/*.hin', 'pic', 2)
for f in glob.glob(N + '/pic/menu_[tasr][0-9].pic'): os.remove(f)
put('sub.fnt', 'font'); put('maps/*.kmp', 'map', 30); put('pack/map/map.dat', 'map'); put('ui/items.bin', 'ui'); put('ui/steps.bin', 'ui'); put('ui/words.txt', 'ui'); shutil.copy(B + '/config/itemview.txt', N + '/ui/')
for f in ('props', 'fx', 'lamp'): put('props/%s.bin' % f, 'props')
for x, n in (('*.s3e', 58), ('*.msg', 61), ('rooms.txt', 1), ('stagewalls.bin', 1), ('stagemdl.txt', 1), ('itemmdl.txt', 1)): put('pack/events/' + x, 'events', n)
put('opening/*.sub', 'audio', 5); put('opening/*.pic', 'pic', 3); put('opening/map.hkp', 'map'); shutil.copy(B + '/config/opening_marks.txt', N + '/map/marks.txt')
tool('mksceneroom.py', W + '/hds', N + '/rooms/tiles.txt', N + '/events/sceneroom.txt'); tool('mknext.py', N); tool('mkkinds.py', P + '/demo', N + '/demo/kinds.txt')
if subprocess.run([sys.executable, B + '/converter/hdkscript.py', W + '/opening/main.hks', N + '/script/main.hdc']).returncode: sys.exit('start script')
tool('mksums.py', N); print(sum(len(f) for _, _, f in os.walk(N)), 'files')
