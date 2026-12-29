#!/usr/bin/env python3
"""HIKARI DEMAKE KIT: gameplay figures = reduced model (.hka with its bind pose) + clips cut from the install's .anm files.
Frame ranges are behaviour facts read from the open 3DS port (enemy.c / move.c / combat.c tables). GPL-3.0-or-later.
usage: mkgameactors.py <install data dir> <dir of reduced models> <player model .hka> <out dir>"""
import os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, '..', 'converter'))
import hdkpose
import numpy as np
from euler_audit import near, wrap
data, mdir, player, out = sys.argv[1:5]; os.makedirs(out, exist_ok=True)
# name: (model hka, anm, step (source frames per kept frame), {clip: (first, last, loop, speed/2048)})
E = {
 'scu_scu': ('chr/scu/scu.anm', dict(idle=(0, 14, 1, 1), walk=(15, 45, 1, 1), attack=(77, 100, 0, .6), hurt=(101, 120, 0, 1), hurtl=(184, 203, 0, 1), hurtr=(204, 224, 0, 1), down=(315, 337, 0, 1), crawl=(46, 62, 1, 2), rise=(537, 583, 0, 1), writhe=(675, 689, 1, 1), lie=(367, 367, 0, 1))),
 'mkn_mkn': ('chr/mkn/mkn.anm', dict(idle=(0, 23, 1, 1), walk=(24, 54, 1, 1), attack=(55, 89, 0, 1), hurt=(125, 142, 0, 1), hurtl=(193, 212, 0, 1), hurtr=(213, 232, 0, 1), down=(340, 356, 0, .73), lie=(355, 355, 0, 1), attack2=(90, 124, 0, 1), rise=(471, 514, 0, 1), writhe=(646, 661, 1, 1))),
 'nse_nse': ('chr/nse/nse.anm', dict(idle=(0, 16, 1, 1), walk=(17, 50, 1, 1), attack=(51, 82, 0, 1), hurt=(117, 135, 0, 1), hurtl=(205, 228, 0, 1), hurtr=(229, 252, 0, 1), down=(368, 396, 0, 1), lie=(395, 395, 0, 1), attack2=(83, 116, 0, 1), rise=(558, 592, 0, 1), writhe=(632, 642, 1, 1))),
 'tyu_tyu': ('chr/tyu/tyu.anm', dict(idle=(0, 0, 1, 1), walk=(0, 7, 1, 1))),
 'red_red': ('chr/red/red.anm', dict(idle=(306, 323, 1, 1), walk=(0, 29, 1, .625), attack=(30, 96, 0, 1), hurt=(245, 255, 0, 1), long=(97, 216, 0, 1), side=(217, 244, 0, 1), shove=(245, 255, 0, 1), hold=(271, 294, 1, 1), letgo=(295, 305, 0, 1), bars=(324, 372, 1, 1))),
 'pap_pap': ('chr/pap/pap.anm', dict(idle=(0, 21, 1, 1), walk=(22, 49, 1, 1), attack=(70, 93, 1, 1), hurt=(114, 126, 0, 1), down=(294, 325, 0, 1), writhe=(555, 572, 1, 1), rise=(522, 554, 0, 1), lunge=(50, 69, 0, 1), back=(94, 113, 0, 1), lie=(621, 621, 0, 1))),
 'oni_oni': ('chr/oni/oni.anm', dict(idle=(0, 17, 1, 1), walk=(18, 63, 1, 1), attack=(64, 102, 0, 1), hurt=(128, 149, 0, 1), swing0=(223, 235, 0, 1), swings=(236, 264, 1, 1), swing1=(265, 277, 0, 1), down=(307, 335, 0, 1), lie=(358, 359, 0, 1))),
 'arm_arm': ('chr/arm/arm.anm', dict(idle=(0, 48, 1, 1), walk=(49, 82, 1, 1), attack=(83, 99, 0, 1), hurt=(117, 132, 0, 1), down=(273, 338, 0, 1), lie=(338, 338, 0, 1))),
 'edi_lll_edi': ('chr/edi/lll_edi.anm', dict(idle=(0, 9, 1, .1875), walk=(10, 33, 1, 1), attack=(122, 163, 0, 1), hurt=(272, 286, 0, 1), down=(197, 256, 0, 1), lie=(256, 256, 0, 1), run=(34, 57, 1, 1), left=(58, 77, 0, 1), right=(78, 97, 0, 1), aim=(98, 121, 0, 1), punch=(164, 196, 0, .75), hurt2=(332, 346, 0, 1))),
 'ike_ike': ('chr/ike/ike.anm', dict(idle=(0, 22, 1, 1), walk=(0, 22, 1, 1), attack=(466, 493, 0, 1), hurt=(126, 144, 0, 1), down=(494, 516, 0, 1), lie=(516, 516, 0, 1), grab=(23, 54, 0, 1), hold=(87, 110, 1, 1), letgo=(111, 125, 0, 1), hurt2=(202, 234, 0, 1))),
 'mar_lll_mar': ('chr/mar/lll_mar.anm', dict(idle=(0, 9, 1, .1875), walk=(10, 33, 1, .75, 1), run=(34, 57, 1, .875, 1))),
 'xoo_xoo': ('chr/nse/nse.anm', dict(idle=(0, 16, 1, 1), walk=(17, 50, 1, 1), attack=(51, 82, 0, 1), hurt=(117, 135, 0, 1), hurtl=(205, 228, 0, 1), hurtr=(229, 252, 0, 1), down=(368, 396, 0, 1), lie=(395, 395, 0, 1), attack2=(83, 116, 0, 1), rise=(558, 592, 0, 1), writhe=(632, 642, 1, 1))),
 'bos_bos': ('chr/bos/bos.anm', dict(idle=(0, 58, 1, 1), walk=(0, 58, 1, 1), attack=(59, 73, 0, 1), hurt=(146, 172, 0, 1), down=(146, 172, 0, 1), lie=(197, 227, 1, 1), catch=(74, 88, 0, .75), hold=(89, 112, 1, 1), letgo=(113, 136, 0, 1), miss=(137, 145, 0, 1), swipe=(173, 196, 0, 1))),
}
def ranges(path, model, clips, step=2):
    par, rest, bind = hdkpose.model_of(model); nb = len(par)
    d = open(os.path.join(data, path), 'rb').read(); res = {}
    return par, rest, bind, d
def pack(model, frames, clips, step, name):
    q = os.path.join(os.environ.get('BODY', '-'), name + '.hka')      # BODY=dir: keep the bodies of the figures there, only new clips
    if os.path.exists(q): model = open(q, 'rb').read()
    nb, np_ = model[4], model[5]; ho = 8 + nb * 8; first = struct.unpack_from('<I', model, ho + 4)[0]; coff = struct.unpack_from('<I', model, ho + np_ * 8 + 16)[0]
    shift = 20 * len(clips) - (first - (ho + np_ * 8))        # clip table grows or shrinks: move the parts
    head = bytearray(model[:ho]); head[6] = len(clips); parts = bytearray()
    for i in range(np_):
        b, z, w, off = struct.unpack_from('<BBHI', model, ho + i * 8); parts += struct.pack('<BBHI', b, z, w, off + shift)
    body = model[first:coff]; off = ho + np_ * 8 + 20 * len(clips) + len(body); tab = bytearray(); blob = bytearray()
    for cn, q in clips.items():
        a, b, loop, sp = q[:4]; st = q[4] if len(q) > 4 else step                      # a fifth number: its own step (1 = every picture of the original)
        idx = [min(k, len(frames) - 1) for k in range(a, b + 1, st)]; F = np.array([frames[k] for k in idx]).astype(int); A = F[..., :3] & 32767
        for i in range(1, len(A)): A[i] = near(A[i - 1], A[i])                          # the angles nearest to the pose before: the engine mixes them one by one
        F[..., :3] = A; dr = np.abs(wrap(A - A[:1])).max((0, 2)) > 10; dt = np.abs(F[..., 3:] - F[:1, :, 3:]).max((0, 2)) > 3      # 0.1 degrees, 0.7 mm
        ir, it = np.where(dr)[0], np.where(dt)[0]; fr = bytes([len(ir), len(it), *ir, *it]); fr += b'\0' * (len(fr) & 1) + F[0].astype('<i2').tobytes()
        fr += np.concatenate([A[:, ir].reshape(len(A), -1), F[:, it, 3:].reshape(len(A), -1)], 1).astype('<i2').tobytes(); fr += b'\0' * (-len(fr) & 3)
        tab += struct.pack('<12sBBHI', cn.encode(), max(1, round(30 * sp / st)), loop | 2, len(idx), off + len(blob)); blob += fr
    o = bytes(head + parts + tab + body + blob); open(os.path.join(out, name + '.hka'), 'wb').write(o)
    print('%-12s %3d bones %2d clips %4d KB (%d source frames)' % (name, nb, len(clips), len(o) // 1024, len(frames)))
for n, (anm, clips) in E.items():
    mp = os.path.join(mdir, n + '.hka')
    if anm.startswith('chr/nse') and n == 'xoo_xoo' and os.path.exists(os.path.join(data, 'chr/xoo/xoo.anm')): anm = 'chr/xoo/xoo.anm'
    if not os.path.exists(mp): print('missing', n); continue
    m = open(mp, 'rb').read(); d = open(os.path.join(data, anm), 'rb').read()
    dec = hdkpose.Decoder(*hdkpose.model_of(m)); fr = hdkpose.read_all(d, dec)
    for f in fr:                                              # walk in place: the engine moves the figure
        for b in range(len(dec.par)):
            if dec.par[b] == 255: f[b, 3] = 0; f[b, 5] = 0
    pack(m, fr, clips, 3 if n == 'red_red' else 2, n)
# James: the 71-bone figure driven by the 41-bone gameplay clips (same first 41 bones), fingers stay in the bind pose
m = open(player, 'rb').read(); par, rest, bind = hdkpose.model_of(open(os.path.join(mdir, 'jms_hhh_jms.hka'), 'rb').read()); nb = len(par)
J = {}
def jam(path, sel):
    d = open(os.path.join(data, path), 'rb').read(); dec = hdkpose.Decoder(par[:41], rest[:41], bind[:41]); fr = hdkpose.read_all(d, dec); r = []
    for f in fr:
        g = np.zeros((nb, 6), np.int32); g[:, :3] = np.array(bind) & 32767; g[:41] = f
        for b in range(41):
            if par[b] == 255: g[b, 3] = 0; g[b, 5] = 0
        r.append(g)
    return r
base = jam('chr/jms/jms_basic1.anm', None); kaku = jam('chr/jms/jms_wpkaku.anm', None); hand = jam('chr/jms/jms_wphand.anm', None)
allf = base + kaku + hand; k0 = len(base); h0 = k0 + len(kaku)
print('James clips: basic1 %d, plank %d, handgun %d frames' % (len(base), len(kaku), len(hand)))
clips = dict(idle=(1, 10, 1, .125), walk=(51, 74, 1, .6875, 1), run=(123, 146, 1, .875, 1), back=(75, 98, 1, .75, 1), roundR=(14, 28, 1, .625, 2), roundL=(34, 48, 1, .625, 2), swing=(k0 + 776, k0 + 797, 0, .75), swing2=(k0 + 810, k0 + 831, 0, .75), turn=(k0 + 800, k0 + 809, 0, .5), turn2=(k0 + 834, k0 + 843, 0, .75), ready2=(k0 + 756, k0 + 765, 1, .156), aim=(h0 + 771, h0 + 771, 0, 1), shot=(h0 + 772, h0 + 786, 0, 1), ready=(k0 + 746, k0 + 755, 1, .156), hurt=(453, 470, 0, .5), die=(256, 268, 0, .5), stomp=(702, 719, 0, .3))
pack(m, allf, clips, 3, 'player')

# Maria as the player (Born From a Wish): her own weapon sets hold the base moves at the same frames as James' (3DS port, move.c)
mp = os.environ.get('GRIP') or os.path.join(mdir, 'mar_lxx_mar.hka')      # in play her hands hold a weapon
if os.path.exists(os.path.join(data, 'chr2/mar/xmar_wpnone.anm')) and os.path.exists(mp):
    m = open(mp, 'rb').read(); F = []; at = {}
    for w in ('none', 'knif', 'colt'):
        dec = hdkpose.Decoder(*hdkpose.model_of(m)); fr = hdkpose.read_all(open(os.path.join(data, 'chr2/mar/xmar_wp%s.anm' % w), 'rb').read(), dec); at[w] = len(F)
        for f in fr:
            for b in range(len(dec.par)):
                if dec.par[b] == 255: f[b, 3] = 0; f[b, 5] = 0
            F.append(f)
    k, c = at['knif'], at['colt']; print('Maria clips:', at, len(F))
    pack(m, F, dict(idle=(1, 10, 1, .125), walk=(51, 74, 1, .6875, 1), run=(123, 146, 1, .875, 1), back=(75, 98, 1, .75, 1), roundR=(14, 28, 1, .625, 2), roundL=(34, 48, 1, .625, 2), swing=(k + 776, k + 797, 0, .75), swing2=(k + 810, k + 831, 0, .75), turn=(k + 798, k + 809, 0, .5), turn2=(k + 832, k + 843, 0, .75), ready2=(k + 756, k + 765, 1, .156), aim=(c + 771, c + 771, 0, 1), shot=(c + 771, c + 786, 0, 1), ready=(k + 746, k + 755, 1, .156), hurt=(453, 470, 0, .5), die=(256, 268, 0, .5), stomp=(702, 719, 0, .3)), 3, 'player_mar')
