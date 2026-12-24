#!/usr/bin/env python3
"""aa_tile.py <outdir>

Writes the Main Menu's Android Auto tile (original artwork: a phone casting
to a screen) as SVG in the three states the stock tile bitmaps use, named
after the stock image ids it replaces (lsd/images/HMISystemD4, 69x65):

  9088.svg  normal     (stock: silver)
  9089.svg  dimmed     (stock: dark, the disabled look)
  9090.svg  highlight  (stock: coloured, the focused look; blue like 9093)

tools/icons/Makefile renders them to PNG with rsvg-convert; build_aa_hmi.sh
packs the PNGs into aa_hmi.jar as aa_icons/<id>.png, and FwHMI serves them
for those ids.
"""
import os
import sys

W, H = 69, 65

STATES = {
    '9088': dict(f1='#fbfbfb', f2='#8c8c8c', f3='#5e5e5e', s1='#2b2b2b', s2='#000000', g='#f4f4f4'),
    '9089': dict(f1='#5a5a5a', f2='#303030', f3='#202020', s1='#161616', s2='#000000', g='#5c5c5c'),
    '9090': dict(f1='#fbfbfb', f2='#9a9a9a', f3='#5e5e5e', s1='#a9e1ff', s2='#2a86d6', g='#ffffff'),
}


def defs(c):
    return f'''<defs>
 <linearGradient id="fr" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="{c['f1']}"/><stop offset=".55" stop-color="{c['f2']}"/><stop offset="1" stop-color="{c['f3']}"/></linearGradient>
 <linearGradient id="sc" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="{c['s1']}"/><stop offset="1" stop-color="{c['s2']}"/></linearGradient>
 <linearGradient id="gl" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffffff" stop-opacity=".28"/><stop offset=".5" stop-color="#ffffff" stop-opacity="0"/></linearGradient>
 <filter id="sh" x="-20%" y="-20%" width="140%" height="140%"><feGaussianBlur in="SourceAlpha" stdDeviation=".8"/><feOffset dy=".8"/><feComponentTransfer><feFuncA type="linear" slope=".7"/></feComponentTransfer><feMerge><feMergeNode/><feMergeNode in="SourceGraphic"/></feMerge></filter>
</defs>'''


def screen(x, y, w, h):
    return f'''<g filter="url(#sh)">
 <rect x="{x}" y="{y}" width="{w}" height="{h}" rx="5" fill="url(#fr)"/>
 <rect x="{x + 3}" y="{y + 3}" width="{w - 6}" height="{h - 6}" rx="2.5" fill="url(#sc)"/>
 <rect x="{x + 3}" y="{y + 3}" width="{w - 6}" height="{(h - 6) / 2}" rx="2.5" fill="url(#gl)"/>
</g>'''


def phone(x, y, w, h):
    return f'''<g filter="url(#sh)">
 <rect x="{x}" y="{y}" width="{w}" height="{h}" rx="5.5" fill="url(#fr)"/>
 <rect x="{x + 3}" y="{y + 6}" width="{w - 6}" height="{h - 13}" rx="1.5" fill="url(#sc)"/>
 <rect x="{x + 3}" y="{y + 6}" width="{w - 6}" height="{(h - 13) / 2}" rx="1.5" fill="url(#gl)"/>
 <rect x="{x + w / 2 - 4}" y="{y + 2.3}" width="8" height="1.6" rx=".8" fill="#3a3a3a"/>
 <circle cx="{x + w / 2}" cy="{y + h - 3.6}" r="1.8" fill="#4a4a4a"/>
</g>'''


def car(g, cx, cy, s):
    return f'''<g fill="{g}" transform="translate({cx},{cy}) scale({s})">
 <path d="M-9,-1 L-6.5,-7 Q-6,-8.2 -4.6,-8.2 L4.6,-8.2 Q6,-8.2 6.5,-7 L9,-1 Z"/>
 <rect x="-11" y="-1.5" width="22" height="8" rx="2.4"/>
 <rect x="-10" y="5.5" width="4.5" height="3.6" rx="1"/><rect x="5.5" y="5.5" width="4.5" height="3.6" rx="1"/>
</g><g fill="#000" fill-opacity=".85" transform="translate({cx},{cy}) scale({s})">
 <path d="M-6.6,-2 L-4.9,-6.4 L4.9,-6.4 L6.6,-2 Z"/>
 <circle cx="-7" cy="2.3" r="1.6"/><circle cx="7" cy="2.3" r="1.6"/>
 <rect x="-3.5" y="1.3" width="7" height="2.4" rx=".8"/>
</g>'''


def arcs(g):
    return f'''<g fill="none" stroke="{g}" stroke-linecap="round" stroke-width="2.2">
 <path d="M23.5,28 a4.5,4.5 0 0 1 0,8"/><path d="M25.5,24.5 a8.5,8.5 0 0 1 0,15"/>
</g>'''


def tile(c):
    body = screen(30, 17, 36, 28) + phone(3, 13, 18, 38) + arcs(c['g']) + car(c['g'], 48, 31.5, 0.62)
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" '
            f'viewBox="0 0 {W} {H}">{defs(c)}{body}</svg>\n')


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for name, c in STATES.items():
        with open(os.path.join(out, name + '.svg'), 'w') as f:
            f.write(tile(c))


if __name__ == '__main__':
    main()
