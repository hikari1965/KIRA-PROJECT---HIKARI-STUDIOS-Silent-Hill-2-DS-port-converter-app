#!/usr/bin/env python3
"""KIRA PROJECTS: your own copy of the PC game (Silent Hill 2: Director's Cut) -> a Nintendo DS file. GPL-3.0-or-later.

  make_rom.py --game "<Silent Hill 2 folder>" --work <folder for the work files> --out "<Silent Hill 2.nds>" [--jobs N] [--only task,task] [--check] [--keep]

Every picture, room, figure, sound and text in the result is read from the folder you choose; this program holds none of them (tests/audit.py proves it).
Work is cut into small tasks. A finished task leaves a stamp in <work>/done, so a stopped conversion goes on where it was. Lines for the app:
  @P <0..1> <text>    progress      @E <text>  a problem      @D <file>  done"""
import argparse, glob, hashlib, json, os, shutil, struct, subprocess, sys, time
B = os.path.dirname(os.path.abspath(__file__)); T = B + '/tools/'; C = B + '/converter/'; CF = B + '/config/'
rd = lambda n: [l.split() for l in open(CF + n) if l.strip() and l[0] != '#']
TITLE = 'Silent Hill 2 - Konami;HIKARI studios'          # the two lines of the DS menu
LIMIT = 495 << 20
def say(*a): print(*a, flush=True)
def stop(t): say('@E ' + t.replace('\n', ' ')); sys.exit(2)

class Task:
    def __init__(s, name, group, cmds, need=(), weight=1, out=(), env=None, cwd=None): s.name, s.group, s.cmds, s.need, s.weight, s.out, s.env = name, group, cmds, list(need), weight, out, env or {}

def tasks(a):
    G, D, W, L = a.game, a.game + '/data', a.work, a.work; PK = L + '/pack'; NF = L + '/nitrofs'; py = [sys.executable]; R = []
    def add(*x, **k): R.append(Task(*x, **k)); return R[-1].name
    p = lambda f, *x: py + [f, *map(str, x)]
    # --- tables
    t1 = add('tables', 'tables', [p(B + '/packdata.py', G, PK, 'collision,events,texts,lighting,pics,maps,sound')], weight=40, out=[PK + '/events/s01.s3e', PK + '/events/mcard.msg', PK + '/events/option.msg', PK + '/events/pause.msg', PK + '/map/map.dat', PK + '/lighting.txt', PK + '/sound/bgm.bin'])
    t2 = add('scenetables', 'tables', [p(B + '/packdata.py', G, PK, 'demos')], need=[t1], weight=830, out=[PK + '/demo/demos.txt'])
    t3 = add('objecttables', 'tables', [p(B + '/packdata.py', G, PK, 'stagemodels')], need=[t2], weight=45, out=[PK + '/events/stagemdl.txt'])
    fx = add('scenefix', 'tables', [p(T + 'fixdem.py', G, PK + '/demo', B + '/sh2conv', L + '/demfix'), p(B + '/small.py', 'overlay', L + '/demfix', PK + '/demo')], need=[t2], weight=9)
    add('words', 'tables', [p(B + '/small.py', 'words', G + '/sh2pc.exe', L + '/ui/words.txt')], weight=1, out=[L + '/ui/words.txt'])
    en = add('cameras', 'tables', [p(T + 'mkcamfog.py', D, PK, NF)], need=[t1], weight=1, out=[NF + '/events/env.txt'])
    og = add('places', 'tables', [p(T + 'roomorigins_all.py', G, L + '/origins.json'), p(B + '/small.py', 'origins', L + '/origins.json', CF + 'origins_fix.json')], weight=49, out=[L + '/origins.json'])
    # --- figures
    F = []
    for m, tr, wr in rd('figures.txt'):
        thing = m.startswith('item_') and not m.startswith(('item_dm', 'item_mx2')) or m == 'boat_boat'; thing = thing or m in ('item_dm2', 'item_dmr', 'item_mx2'); o = '%s/actor2/%s.hka' % (L, m)
        c = [p(C + 'hdkchar_sh2.py', 'convert', '--game', G, '--model', '@MODEL:' + m, '--bind-idle', '--max-tris', tr, '--out', o), p(C + 'hkastrip.py', o)] + ([] if thing else [p(C + 'hkanormal.py', o)])
        F.append(add('fig_' + m, 'figures', c, weight=17, out=[o], env=dict(WRAP=wr, **({'ONEPOT': '1'} if thing else {}))))
    o = L + '/grip/mar_lxx_grip.hka'; F.append(add('fig_grip', 'figures', [p(C + 'hdkchar_sh2.py', 'convert', '--game', G, '--model', '@MODEL:mar_lxx_mar', '--bind-idle', '--max-tris', '620', '--out', o), p(C + 'hkastrip.py', o), p(C + 'hkanormal.py', o)], weight=17, out=[o], env=dict(WRAP='1', HANDS='5,6')))
    for x in rd('near.txt'):
        kind, n, tr = x[:3]; o = L + {'hi': '/hi/%s_x.hka', 'thing': '/hi/%s_x.hka', 'mid': '/mid/%s_m.hka', 'en': '/en/%s_m.hka'}[kind] % n
        c = p(C + 'hdkchar_hi.py', '--game', G, '--model', '@MODEL:' + n, '--out', o); ev = {}
        if kind == 'hi': c += ['--head', '22' if n.startswith('edi') else '12', '--mid', tr]
        elif kind == 'mid': c += ['--max-tris', tr, '--head', '9', '--small']
        elif kind == 'en': c += ['--thing', '--max-tris', tr] + (['--mid', x[3]] if x[3] != '0' else []); ev = dict(CREATURE='2' if n in ('red_red', 'oni_oni') else '1', SOLID='' if n == 'tyu_tyu' else '1')
        else: c += ['--thing', '--max-tris', tr]
        add('near_%s_%s' % (kind, n), 'figures', [c], weight={'thing': 23, 'en': 90}.get(kind, 250), out=[o], env=ev)
    add('clips', 'figures', [p(T + 'mkgameactors.py', D, L + '/actor2', L + '/actor2/jms_hhh_jms.hka', L + '/actorG'), p(T + 'mkbed.py', D, L + '/actor2', L + '/actorG')], need=F, env=dict(GRIP=L + '/grip/mar_lxx_grip.hka'), weight=34, out=[L + '/actorG/player.hka'])
    for n, m, rigid, tr in rd('hands.txt'): o = '%s/actorG/hand%s.hka' % (L, n); add('hand' + n, 'figures', [p(C + 'hdkchar_sh2.py', 'convert', '--game', G, '--model', '@MODEL:' + m, '--bind-idle', '--max-tris', tr, '--out', o), p(C + 'hkastrip.py', o)], weight=3, out=[o], env=dict(RIGID=rigid, WRAP='0'))
    # --- staged scenes
    sc = add('scenes', 'scenes', [p(C + 'hdkscene.py', '--data', D, '--dem', PK + '/demo', '--actors', L + '/actor2', '--out', L + '/hds'), p(B + '/small.py', 'scenecams', L + '/hds', L + '/scenecams.json')], need=F + [fx], weight=294, out=[L + '/hds/geki.hds', L + '/scenecams.json'])
    add('lamps', 'scenes', [p(T + 'mkfiglight.py', '--pack', PK, '--dem', PK + '/demo', '--hds', L + '/hds', '--out', L + '/lgt')], need=[sc, t1], weight=2, out=[L + '/lgt/figlight.bin'])
    # --- rooms
    Z = []; old = {x[0] for x in rd('rooms_left_out.txt')}
    for (r,) in rd('rooms.txt'):
        if r in old: continue
        c = p(B + '/room.py', r, G, L); o = '%s/packed/%s.hdr' % (L, r)
        Z.append(add('room_' + r, 'rooms', [c], need=[og, en, sc], weight=430 if r[0] == 'c' else 170, out=[o]))
    # --- films and sound
    for (n,) in rd('films.txt'):
        q = ['--q', '4', '--maxrate', '1700k'] if n in ('credits', 'end', 'end_dog', 'end_wish') else ['--q', '2', '--maxrate', '3000k']; o = '%s/movie/%s.hkm' % (L, n)
        add('film_' + n, 'films', [p(C + 'hdkmpeg.py', '%s/movie/%s.bik' % (D, n), o, *q, '--fps', 20)], weight=max(5, os.path.getsize('%s/movie/%s.bik' % (D, n)) >> 19) if os.path.exists('%s/movie/%s.bik' % (D, n)) else 5, out=[o])
        add('filmsound_' + n, 'sound', [p(T + 'mkfilmsound.py', D + '/movie', L + '/audio', n)], weight=5, out=['%s/audio/%s.hda' % (L, 'ending' if n == 'end' else n)])
    add('voices', 'sound', [p(T + 'afs.py', D + '/sound/adx/voice/voice.afs', L + '/voice', CF + 'voices.txt'), p(T + 'mksound.py', 'voice', L + '/voice', L + '/snd/voice', 16000)], weight=209, out=[L + '/snd/voice/v000.hda'])
    add('opening', 'pictures', [p(B + '/small.py', 'opening', G, PK, L + '/opening')], need=[fx], weight=2, out=[L + '/opening/main.hks', L + '/opening/v118.sub', L + '/opening/redpaper.pic', L + '/opening/map.hkp'])
    add('music', 'sound', [p(T + 'mksound.py', 'music', PK + '/sound', L + '/snd/music', 16000)], need=[t1], weight=74)
    add('effects', 'sound', [p(T + 'mksound.py', 'se', PK + '/sound/se/se.bnk', L + '/snd/se.hsb')], need=[t1], weight=2, out=[L + '/snd/se.hsb'])
    # --- pictures
    S = B + '/sh2conv'; ft = add('letters', 'pictures', [p(T + 'mkfont.py', a.font, L + '/sub.fnt', 10)], weight=2, out=[L + '/sub.fnt'])
    st = add('stills', 'pictures', [p(T + 'mkstills.py', D, L + '/stills'), p(T + 'mkdial.py', D + '/pic', L + '/stills')], weight=62, out=[L + '/stills/pic/apt_p_safe_close.pic'])
    add('title', 'pictures', [p(T + 'mktitle.py', D, S, L + '/title'), p(T + 'mkmenu.py', D, S, L + '/title', L + '/sub.fnt')], need=[ft], weight=6, out=[L + '/title/title.lgo'])
    add('maps', 'pictures', [p(T + 'mkmaps.py', D, PK + '/map/map.dat', L + '/maps')], need=[t1], weight=300)
    add('items', 'pictures', [p(T + 'mkitems.py', G, L + '/ui/items.bin')], weight=8, out=[L + '/ui/items.bin'])
    add('sparks', 'pictures', [p(T + 'mkfx.py', D, S, L + '/props/fx.bin')], weight=5, out=[L + '/props/fx.bin'])
    add('lamp', 'pictures', [p(T + 'mklamp.py', D, L + '/props/lamp.bin')], weight=5, out=[L + '/props/lamp.bin'])
    add('start', 'pictures', [p(T + 'mkintro.py', D, L + '/intro')], weight=11, out=[L + '/intro/intro.hin', L + '/intro/logo.hin'])
    add('steps', 'pictures', [p(T + 'mksteps.py', D, L + '/ui/steps.bin')], weight=2, out=[L + '/ui/steps.bin'])
    add('icon', 'pictures', [p(B + '/small.py', 'icon', D + '/movie/toilet.bik', L + '/icon.png')], weight=2, out=[L + '/icon.png'])
    add('objects', 'pictures', [p(T + 'mkprops.py', D, PK + '/events', L + '/props/p1.bin'), p(T + 'mkprops.py', D, PK + '/events', L + '/props/props.bin', '--list', CF + 'itemview.txt', '--add', L + '/props/p1.bin')], need=[t3], weight=900, out=[L + '/props/props.bin'], env=dict(JOBS='2'))
    add('join', 'rom', [p(B + '/assemble.py', G, L)], need=[t.name for t in R], weight=52, out=[L + '/nitrofs/rooms/sums.bin'])
    return R

def model(D, m):
    """'agl_agl' -> the model file of that name in the install"""
    if '/' in m: return m
    s = m.split('_', 1)[1] + '.mdl'; g = sorted(glob.glob(D + '/chr*/*/' + s))
    if not g: raise RuntimeError('no model ' + m)
    return os.path.relpath(g[0], D)

def run(a, R):
    env = dict(os.environ, KIRA_WORK=a.work, SH2=a.game, SH2CONV=B + '/sh2conv', FFMPEG=a.ffmpeg, PATH=os.path.dirname(a.ffmpeg) + ':' + os.environ.get('PATH', '/usr/bin:/bin'), PYTHONDONTWRITEBYTECODE='1', N='1', JOBS=str(min(4, a.jobs)),
               OMP_NUM_THREADS='1', OPENBLAS_NUM_THREADS='1', VECLIB_MAXIMUM_THREADS='1', PYTHONPATH=''); [env.pop(k, 0) for k in ('PYTHONHOME', '__PYVENV_LAUNCHER__')]
    dn, lg = a.work + '/done/', a.work + '/log/'; [os.makedirs(x, exist_ok=True) for x in (dn, lg, *(a.work + '/' + q for q in 'actor2 actorG hi mid en movie audio snd voice props ui title maps stills hds lgt intro packed raw demfix grip'.split()))]
    ok = lambda t: os.path.exists(dn + t.name) and all(os.path.exists(o) and os.path.getsize(o) for o in t.out)
    if a.only: R = [t for t in R if any(t.name == q or t.name.startswith(q + '_') for q in a.only.split(','))]
    names = {t.name for t in R}; done = {t.name for t in R if ok(t)}; tot = sum(t.weight for t in R); act = {}; t0 = time.time(); left = [t for t in R if t.name not in done]; bad = []
    way = {}                                                    # what the longest chain of parts waits for comes first
    for t in reversed(R): way[t.name] = way.get(t.name, 0) + t.weight; [way.__setitem__(n, max(way.get(n, 0), way[t.name])) for n in t.need]
    WORD = dict(tables='Reading the tables of the game', figures='Figures and motions', scenes='Staged scenes', rooms='Rooms', films='Films', sound='Voices, music and sounds', pictures='Pictures, maps and objects', rom='Putting the game together')
    def show():
        d = sum(t.weight for t in R if t.name in done) + sum(.5 * x[0].weight for x in act.values()); g = [x[0].group for x in act.values()]; g = max(set(g), key=g.count) if g else next((t.group for t in left if t.name not in done), 'rom')
        k = [t for t in R if t.group == g]; say('@P %.4f %s (%d of %d)' % (d / tot, WORD[g], sum(t.name in done for t in k), len(k)))
    def start(t):
        cm = [[('%s' % model(a.game + '/data', x[7:])) if x.startswith('@MODEL:') else x for x in c] for c in t.cmds]; f = open(lg + t.name + '.txt', 'w')
        # the commands of a task run one after another; the first that fails ends it
        sh = ' && '.join(' '.join("'%s'" % x.replace("'", "'\\''") for x in c) for c in cm); return subprocess.Popen(['/bin/bash', '-c', sh], stdout=f, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, env=dict(env, **t.env), cwd=a.work, start_new_session=True)
    show()
    try:
        while left or act:
            if os.path.exists(a.work + '/STOP'): raise KeyboardInterrupt
            free = a.jobs - len(act)
            if True:                                               # a part that failed does not stop the others: only what needs it waits
                for t in sorted((t for t in left if all(n in done or n not in names for n in t.need)), key=lambda t: -way[t.name])[:max(0, free)]: left.remove(t); act[t.name] = (t, start(t), time.time())
            ch = False
            for n, (t, q, s) in list(act.items()):
                if q.poll() is None: continue
                del act[n]; ch = True
                if q.returncode == 0 and all(os.path.exists(o) and os.path.getsize(o) for o in t.out): open(dn + n, 'w').write('%.0f s\n' % (time.time() - s)); done.add(n)
                else: bad.append(n); say('@F %s (log: %slog/%s.txt)' % (n, a.work + '/', n))
            if ch: show()
            if left and not act and not any(all(n in done or n not in names for n in t.need) for t in left): break
            time.sleep(.2)
    except KeyboardInterrupt:
        for t, q, _ in act.values():
            try: os.killpg(q.pid, 15)
            except OSError: pass
        stop('Stopped. Press the button again to go on from here.')
    if bad:
        x = open(lg + bad[0] + '.txt', errors='replace').read().strip().split('\n'); stop('The step "%s" did not work: %s' % (bad[0], x[-1][:200]))
    say('converted in %d min' % ((time.time() - t0) / 60))

def rom(a):
    N = a.work + '/nitrofs'; o = a.work + '/rom.nds'; E = B + '/bin/'
    for f in ('ndstool', 'arm9.elf', 'arm7.elf'):
        if not os.path.exists(E + f): stop('The DS engine is missing (%s). Build it first: engine/build_engine.sh' % f)
    say('@P 0.985 Writing the DS file'); r = subprocess.run([E + 'ndstool', '-c', o, '-7', E + 'arm7.elf', '-9', E + 'arm9.elf', '-b', a.work + '/icon.png', TITLE, '-d', N], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode or not os.path.exists(o): stop('The DS file could not be written: ' + r.stdout[-200:])
    r = subprocess.run([sys.executable, T + 'dsifront.py', o], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode: stop('The DS file could not be finished: ' + r.stdout[-200:])
    z = os.path.getsize(o)
    if z > LIMIT: stop('The DS file came out too large (%d MB).' % (z >> 20))
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True); shutil.move(o, a.out + '.part'); os.replace(a.out + '.part', a.out); say('@P 1 Done, %d MB' % (z >> 20)); say('@D ' + a.out)

def check(game):
    """the Director's Cut and nothing else: the program by its bytes, the data by names and sizes (sh2conv/gameversion.py)"""
    sys.path.insert(0, B + '/sh2conv'); import gameversion as V
    if not os.path.isfile(game + '/sh2pc.exe') or not os.path.isdir(game + '/data'): stop('This is not the game folder. Choose the installed "Silent Hill 2" folder: it holds sh2pc.exe and a folder named data.')
    exe, notes, why = V.check(game); [say(n) for n in notes]
    if why: stop(why)
    want, have = V.read_manifest(), V.scan(game + '/data'); miss = [r for r in want if have.get(r) != want[r]]
    if miss: stop('%d files of your copy are missing or changed (first: data/%s). Install the game again from its discs, without mods.' % (len(miss), miss[0]))
    say('Your copy: the PC Director\'s Cut, complete (%d files).' % len(want))

def own(a):
    """the work folder is emptied at the end: it must be ours (new, empty, or marked by us). Parts made by another version of the converter are made again."""
    key = hashlib.md5(b''.join(open(f, 'rb').read() for d in ('', '/tools', '/converter', '/converter/hdk', '/converter/hdk/readers', '/sh2conv', '/config') for f in sorted(glob.glob(B + d + '/*')) if f.endswith(('.py', '.txt', '.json', '.tsv', '.c')))).hexdigest(); m = a.work + '/KIRA_WORK'
    if os.path.isdir(a.work) and [f for f in os.listdir(a.work) if f != '.DS_Store'] and not os.path.exists(m): stop('The work folder is not empty and was not made by this program. Choose a new one: ' + a.work)
    os.makedirs(a.work, exist_ok=True)
    if os.path.exists(m) and open(m).read() != key and not os.environ.get('KIRA_SAMEWORK'):
        for f in os.listdir(a.work): q = a.work + '/' + f; shutil.rmtree(q) if os.path.isdir(q) and not os.path.islink(q) else os.remove(q)
    open(m, 'w').write(key)

def main():
    p = argparse.ArgumentParser(); p.add_argument('--game', required=True); p.add_argument('--work'); p.add_argument('--out'); p.add_argument('--jobs', type=int, default=0); p.add_argument('--only'); p.add_argument('--check', action='store_true'); p.add_argument('--icon', help='only make the cartridge picture (PNG)')
    p.add_argument('--keep', action='store_true', help='keep the work files'); p.add_argument('--ffmpeg', default=os.environ.get('FFMPEG') or shutil.which('ffmpeg') or ''); p.add_argument('--font', default='/System/Library/Fonts/Supplemental/Georgia Bold.ttf'); a = p.parse_args(); a.game = os.path.abspath(os.path.expanduser(a.game))
    if os.path.isfile(a.game + '/../sh2pc.exe') and os.path.basename(a.game).lower() == 'data': a.game = os.path.dirname(a.game)
    check(a.game)
    full = lambda q: os.path.abspath(os.path.expanduser(q)) if q else q; a.game, a.out, a.icon, a.ffmpeg = full(a.game), full(a.out), full(a.icon), full(shutil.which(a.ffmpeg) or a.ffmpeg)      # the steps run in the work folder
    if a.icon: os.environ['FFMPEG'] = a.ffmpeg; sys.exit(subprocess.run([sys.executable, B + '/small.py', 'icon', a.game + '/data/movie/toilet.bik', a.icon]).returncode)
    if a.check: return
    if not a.work or not (a.out or a.only): p.error('--work and --out are needed')
    if not os.path.exists(a.ffmpeg): stop('ffmpeg is missing.')
    a.work = os.path.abspath(os.path.expanduser(a.work)); own(a); a.jobs = a.jobs or max(1, os.cpu_count() or 2)
    if os.path.exists(a.work + '/STOP'): os.remove(a.work + '/STOP')
    if shutil.disk_usage(a.work).free < 6 << 30: stop('There is not enough free space: 6 GB are needed while converting.')
    run(a, tasks(a))
    if a.only: return
    rom(a)
    if not a.keep: shutil.rmtree(a.work, ignore_errors=True)
if __name__ == '__main__': main()
