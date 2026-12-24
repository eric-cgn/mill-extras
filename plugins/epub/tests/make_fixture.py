#!/usr/bin/env python3
"""Write a small EPUB 2 (Gutenberg-style) to the path given: META-INF/container.xml,
OEBPS/content.opf (with an NCX), OEBPS/toc.ncx, and three XHTML chapters."""
import sys, zipfile

CONTAINER = """<?xml version='1.0' encoding='utf-8'?>
<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container" version="1.0">
  <rootfiles>
    <rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/>
  </rootfiles>
</container>
"""

OPF = """<?xml version='1.0' encoding='utf-8'?>
<package xmlns="http://www.idpf.org/2007/opf" version="2.0" unique-identifier="id">
  <metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
    <dc:title>Test &amp; Tonic</dc:title>
    <dc:creator>Jane Austen</dc:creator>
    <dc:identifier id="id">test-1</dc:identifier>
  </metadata>
  <manifest>
    <item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/>
    <item id="c1" href="ch1.xhtml" media-type="application/xhtml+xml"/>
    <item id="c2" href="ch2.xhtml" media-type="application/xhtml+xml"/>
    <item id="c3" href="sub/ch3.xhtml" media-type="application/xhtml+xml"/>
    <item id="css" href="style.css" media-type="text/css"/>
  </manifest>
  <spine toc="ncx">
    <itemref idref="c1"/>
    <itemref idref="c2"/>
    <itemref idref="c3"/>
  </spine>
</package>
"""

NCX = """<?xml version='1.0' encoding='utf-8'?>
<ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1">
  <navMap>
    <navPoint id="n1" playOrder="1"><navLabel><text>Chapter One</text></navLabel><content src="ch1.xhtml"/></navPoint>
    <navPoint id="n2" playOrder="2"><navLabel><text>Chapter Two</text></navLabel><content src="ch2.xhtml"/></navPoint>
    <navPoint id="n3" playOrder="3"><navLabel><text>The Last &lt;Chapter&gt;</text></navLabel><content src="sub/ch3.xhtml"/></navPoint>
  </navMap>
</ncx>
"""

CH = """<?xml version='1.0' encoding='utf-8'?>
<html xmlns="http://www.w3.org/1999/xhtml"><head><title>%s</title>
<link href="style.css" rel="stylesheet" type="text/css"/></head>
<body><h1>%s</h1><p>It is a truth <b>universally</b> acknowledged...</p>
<p><a href="ch2.xhtml">next</a></p></body></html>
"""

with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_STORED) as z:   # stored: the test reads members raw
    z.writestr("META-INF/container.xml", CONTAINER)
    z.writestr("OEBPS/content.opf", OPF)
    z.writestr("OEBPS/toc.ncx", NCX)
    z.writestr("OEBPS/ch1.xhtml", CH % ("One", "Chapter One"))
    z.writestr("OEBPS/ch2.xhtml", CH % ("Two", "Chapter Two"))
    z.writestr("OEBPS/sub/ch3.xhtml", CH % ("Three", "Chapter Three"))
    z.writestr("OEBPS/style.css", "body { margin: 1em }")
print("wrote", sys.argv[1])
