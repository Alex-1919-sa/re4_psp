#!/usr/bin/env python3
"""Check that a disc folder's menu archives fit the sub screen's fixed areas (decomp/src/game/sscrn.cpp).
Usage: menu_fit.py build/disc_ps2only"""
import glob, os, re, sys

disc = sys.argv[1]
src = open(os.path.join(os.path.dirname(__file__), '../../../decomp/src/game/sscrn.cpp')).read()
lim = {n: int(v, 16) for n, v in re.findall(r'#define (SS_SWITCH_SIZE|SS_SHOP_SIZE) (0x[0-9A-Fa-f]+)', src.split('#else')[0])}
size = lambda p: (os.path.getsize(p) + 31) & ~31
objs = max(map(size, glob.glob(disc + '/ss/cmn/map_obj*.dat')))
bad = 0
for lang in sorted(glob.glob(disc + '/ss/*/ss_map.dat')):
    d = os.path.dirname(lang)
    sw = max([size(lang) + objs] + [size('%s/%s.dat' % (d, n)) for n in ('ss_pzzl', 'omk_pzzl', 'ss_file', 'ss_item', 'ss_cap')])
    for what, need, have in (('switch', sw, lim['SS_SWITCH_SIZE']), ('shop', size(d + '/ss_shop.dat'), lim['SS_SHOP_SIZE'])):
        print('%-8s %s need %#x have %#x %s' % (what, d, need, have, 'ok' if need <= have else 'TOO BIG'))
        bad |= need > have
# the fixed slots of read.cpp: option, player, weapon archives
rd = open(os.path.join(os.path.dirname(__file__), '../../../decomp/src/game/read.cpp')).read()
opt = int(re.search(r'#define OPTION_DATA_MAX (0x[0-9A-Fa-f]+)', rd)[1], 16)
for pat, have in (('/ss/*/option.dat', opt), ('/em/pl[0-9a-f][0-9a-f].drs', 0x80904000 - 0x807EC000), ('/em/wep*.drs', 0x70000)):
    for f in glob.glob(disc + pat):
        if size(f) > have:
            print('slot     %s is %#x, have %#x TOO BIG (a .drs also holds sound and module data that does not stay)' % (f, size(f), have))
            bad |= not f.endswith('.drs')
sys.exit(bad)
