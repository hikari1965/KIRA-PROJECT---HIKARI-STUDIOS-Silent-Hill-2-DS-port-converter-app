#!/usr/bin/env python3
"""packdata.py <Silent Hill 2 folder> <out dir> : the tables of the game (events, messages, lights, collision, scenes, sound lists), read from YOUR copy with the
converters of the open 3DS port sh23ds (sh2conv/, by ankushKun, GPL-3.0). Only the steps a DS needs; the 3DS textures are not made. GPL-3.0-or-later."""
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); SC = os.environ.get('SH2CONV') or os.path.join(HERE, 'sh2conv'); sys.path.insert(0, SC)
os.environ['SH2EE'] = '0'                       # the original files only: the DS numbers were tuned on them
import convert; convert.encode_textures = lambda *a, **k: None          # no 3DS pictures
import pack
def main():
    game, out = sys.argv[1:3]; p = pack.Packer(game, out); why = p.problem()
    if why: sys.exit('STOP ' + why)
    p.begin(); f = {i: fn for i, _, fn in p.steps()}
    def texts():                                # save screen, options and pause menu (the 3DS step 'ui' writes them between its pictures)
        import ui; from events_pack import write_msg_langs
        ui.write_options(p.data, p.out); write_msg_langs(p.out, 'mcard.msg', os.path.join(p.data, 'etc', 'message', 'm_card_x_msg')); ui.write_pause(p.out, p.exe)
    f['texts'] = texts
    for a in ('bg', 'bg2'):                     # the list of rooms of every area (the 3DS step 'rooms' writes it beside its pictures)
        d = os.path.join(p.data, a)
        for area in sorted(os.listdir(d)) if os.path.isdir(d) else ():
            if not os.path.isdir(os.path.join(d, area)): continue
            r = sorted(x[:-4] for x in os.listdir(os.path.join(d, area)) if x.lower().endswith('.map') and x[len(area):-4].isdigit()); o = os.path.join(p.out, 'bg', area); os.makedirs(o, exist_ok=True)
            open(os.path.join(o, 'rooms.txt'), 'a').write(''.join(x + '\n' for x in r))
    os.makedirs(os.path.join(p.out, 'sound'), exist_ok=True); s = os.path.join(p.out, 'sound', 'adx')
    if not os.path.lexists(s): os.symlink(os.path.join(p.data, 'sound', 'adx'), s)          # music is read from the install itself
    todo = sys.argv[3].split(',') if len(sys.argv) > 3 else ['collision', 'events', 'texts', 'lighting', 'pics', 'maps', 'sound', 'demos', 'stagemodels']
    for i in todo: t = time.time(); f[i](); print('== %s %.0f s' % (i, time.time() - t), flush=True)
if __name__ == '__main__': main()
