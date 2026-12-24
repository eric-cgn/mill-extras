/* epub.h: the parts of an EPUB package (OCF zip) that make its contents page:
   META-INF/container.xml names the package file (the OPF); the OPF gives the title,
   the author, the manifest (id -> href), the spine (reading order), and the TOC
   (EPUB 3's nav document, or EPUB 2's NCX). Plain C, so tests/test_epub.c runs it
   on a host. 68000 rules: no malloc (the host's memory), fixed caps, one byte at
   a time where it matters. */
#ifndef EPUB_H
#define EPUB_H

#define EPUB_MAX_SPINE 128     /* chapters in the reading order */
#define EPUB_MAX_PATH 160      /* a member's path in the archive */
#define EPUB_MAX_TEXT 128      /* title, author, a TOC label */

typedef struct {
    char title[EPUB_MAX_TEXT];
    char author[EPUB_MAX_TEXT];
    char spine[EPUB_MAX_SPINE][EPUB_MAX_PATH];  /* member paths, reading order */
    char labels[EPUB_MAX_SPINE][EPUB_MAX_TEXT]; /* TOC label per spine item, "" if none */
    char nav_href[EPUB_MAX_PATH];              /* the TOC document's member path, "" if none */
    int count;
} EpubBook;

/* The sink the parser writes through: like the archive cores', so Plugin.c fills it
   with Mill's memory and Write, and the tests with their own. */
typedef struct {
    void *ref;
    void *(*alloc)(void *ref, long n);
    void (*release)(void *ref, void *p);
    int (*out)(void *ref, const unsigned char *p, long n);   /* 0 to go on, nonzero to stop */
} EpubSink;

/* container.xml: the package file's full-path. 0 on success. */
int epub_container(const char *xml, long len, char *out, long size);

/* The OPF (package document): fills book. Hrefs are resolved against opf_dir
   (the OPF's own folder, with a trailing '/', "" for the archive's root).
   Returns 0, or -1 if it isn't an OPF, or the caps were hit (EPUB_MAX_*). */
int epub_opf(const char *xml, long len, const char *opf_dir, EpubBook *book, void *scratch);
/* scratch: EPUB_MAX_SPINE * 288 bytes, heap (the manifest items; too big for a plug-in stack) */

/* The TOC: EPUB 2's NCX (navMap/navPoint) or EPUB 3's nav document, given as
   nav_xml. Labels are matched to spine items by href (resolved against opf_dir).
   Returns 0, or -1 if no labels were found. */
int epub_toc(const char *xml, long len, const char *opf_dir, EpubBook *book);

/* Resolve href against dir ("" or "OEBPS/"): "ch1.xhtml" -> "OEBPS/ch1.xhtml",
   "../x" steps up, absolute "/x" is from the archive's root. 0, or -1 if too long. */
int epub_resolve(const char *dir, const char *href, char *out, long size);

/* A member path as it goes in a "#/" address: %XX for the bytes Mill's URLs can't
   hold. 0, or -1 if too long. */
int epub_url_member(const char *path, char *out, long size);

/* HTML-escape text for a page: & < > " and the controls. 0, or -1 if too long. */
int epub_html_escape(const char *in, long len, char *out, long size);

#endif
