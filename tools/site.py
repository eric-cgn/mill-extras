#!/usr/bin/env python3
'''The Millennium Pack's download site (mill-mp.1in1e6.com), plain HTML 3.2 for classic Macs,
built from the release files in <site>/download: Install-Millennium-Pack-VERSION.bin and .hqx,
and MillExtras-VERSION.image, the Mill Extras Disk. Only the newest few releases are listed
(SHOWN). The newest release's Plug-Ins, the Mill it is for, and its disk's part number come
from this checkout, which the release workflow builds the site from.
python3 tools/site.py <site dir>     writes <site dir>/index.html'''

import os, re, sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import extras as pack

SHOWN = 3   # releases on the page: the newest, and the two before it
MILL_SITE = 'http://mill.1in1e6.com/'
# (file name pattern, what it is), in the order they're listed
KINDS = [('Install-Millennium-Pack-%s.hqx', 'Install Millennium Pack, BinHex'),
         ('Install-Millennium-Pack-%s.bin', 'Install Millennium Pack, MacBinary'),
         ('MillExtras-%s.image', 'Mill Extras Disk, disk image')]

# The page's own words. DRAFT: waiting for the user's wording.
INTRO = 'Plug-Ins for Mill that add formats and services from after 1997.'
FOR_MILL = 'These Plug-Ins are for <A HREF="%s">Mill</A> %s.'


def vkey(v):
    return [int(p) for p in v.split('.')]


def releases(download):
    """[(version, [(file name, size)])], newest first"""
    found = {}
    for f in os.listdir(download):
        m = re.match(r'(?:Install-Millennium-Pack|MillExtras)-([0-9.]+)\.(hqx|bin|image)$', f)
        if m:
            found.setdefault(m.group(1), {})[f] = os.path.getsize(os.path.join(download, f))
    out = [(v, [(pat % v, files[pat % v]) for pat, _ in KINDS if pat % v in files]) for v, files in found.items()]
    return sorted(out, key=lambda kv: vkey(kv[0]), reverse=True)


def links(v, files, newest):
    what = dict((pat % v, w) for pat, w in KINDS)
    if newest:
        what['MillExtras-%s.image' % v] = 'Mill Extras Disk %s, disk image' % pack.part_number()
    return ['<A HREF="download/%s">%s</A> (%s, %dK)' % (f, f, what[f], (size + 1023) // 1024) for f, size in files]


def site(out):
    rel = releases(os.path.join(out, 'download'))[:SHOWN]
    p = ['<!DOCTYPE HTML PUBLIC "-//W3C//DTD HTML 3.2 Final//EN">',
         '<HTML><HEAD><TITLE>Millennium Pack</TITLE></HEAD><BODY>',
         '<H1>Millennium Pack</H1>',
         '<P>' + INTRO,
         '<P>' + FOR_MILL % (MILL_SITE, pack.kit.version())]
    if rel:
        v, files = rel[0]
        p.append('<H2>Download Millennium Pack %s</H2>' % v)
        p.append('<UL>' + ''.join('<LI>' + l for l in links(v, files, True)) + '</UL>')
        p.append('<P><B>Plug-Ins:</B>')
        p.append('<UL>' + ''.join('<LI>' + n for n in pack.labels()) + '</UL>')
        if len(rel) > 1:
            p.append('<H2>Earlier versions</H2>')
            p.append('<UL>' + ''.join('<LI>%s: %s' % (v, ', '.join(links(v, f, False))) for v, f in rel[1:]) + '</UL>')
    p.append('</BODY></HTML>')
    open(os.path.join(out, 'index.html'), 'w', encoding='latin-1', errors='xmlcharrefreplace').write('\n'.join(p) + '\n')


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    site(sys.argv[1])
