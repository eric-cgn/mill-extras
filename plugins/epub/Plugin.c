/* EPUB: a Plug-In for Mill that reads EPUB e-books (OCF zip archives). Opening a
   book offers to browse it, like a zip; the listing is the book's contents: only
   the spine's chapters are listed, in reading order, with the TOC's labels where
   the listing can show them. A chapter opens from inside the archive as an ordinary
   page (Mill reads its XHTML), headed and footed with Previous | Contents | Next
   links (the TOC's labels where there are any), so full screen (Command-K), the
   paging keys, and Command-[ and Command-] through the chapters all work too.
   The zip reading is Mill's own archive core (plugins/archive in the Mill source),
   and the OPF/container/NCX parsing is epub.c's, plain C tested on a host.
   Its About page is its 'TEXT' 128. */
#include <string.h>
#include <Memory.h>

#include "MillPlugIn.h"
#include "archive.h"
#include "gzhost.h"
#include "epub.h"

typedef struct {
    MillPlugIn base;
    MillMethods methods;
    MillFormat formats[1];
} Epub;

/* One run */
typedef struct {
    const MillHost *host;
    MillFormatParams *f;
    ArcHost h;
    GzHost gz;
    ArcRequest r;
    void *d;                 /* a push core's state */
    int done;
    EpubBook book;           /* the book, parsed before listing */
    int book_read;
    int listing_only_spine;  /* 1: the listing shows only the spine's chapters */
    int cur;                 /* the member being served's index in the spine, -1 if none */
    int collecting;          /* a_out appends to cbuf instead of writing the page */
    char *cbuf;
    long csize, clen;
} Run;

static void *a_alloc(void *ref, long n) { return ((Run *)ref)->host->NewMem(n); }
static void a_release(void *ref, void *p) { ((Run *)ref)->host->FreeMem(p); }

/* The listing is the book's contents: only the spine's chapters, in order. */
static int a_entry(void *ref, const ArcEntry *e)
{
    Run *x = ref;
    MillEntry m;
    if (x->listing_only_spine && e->kind == ARC_FILE) {
        int i, found = 0;
        if (x->book_read)
            for (i = 0; i < x->book.count; i++)
                if (!strcmp(x->book.spine[i], e->name)) { found = 1; break; }
        if (!found) return 0;
    }
    memset(&m, 0, sizeof m);
    m.name = e->name;
    m.charset = e->charset == ARC_CP437 ? millCP437 : e->charset == ARC_MACROMAN ? millMacRoman : millLatin1;
    m.kind = e->kind == ARC_FOLDER ? millMemberFolder : e->kind == ARC_LINK ? millMemberLink : millMemberFile;
    m.size = e->size;
    m.packed = e->packed;
    m.modified = e->modified;
    m.mode = e->mode;
    m.comment = e->comment;
    m.pos = e->pos;
    return x->host->Entry(x->f->ref, &m) != noErr;
}


/* Prev | Contents | Next links around a chapter, as the page's own HTML. */
static int a_out(void *ref, const unsigned char *p, long n);

static long nav_put(char *d, const char *s) { long n = 0; while (*s) d[n++] = *s++; return n; }

static int nav_link(Run *x, int i, char **p, char *end)
{
    char href[EPUB_MAX_PATH * 3 + 300], enc[EPUB_MAX_PATH * 3], label[EPUB_MAX_TEXT * 2];
    long n = strlen(x->f->url);
    if (i < 0) {                       /* Contents: the book's listing */
        if (n + 3 > (long)sizeof href) return -1;
        memcpy(href, x->f->url, n); memcpy(href + n, "#/", 2); href[n + 2] = 0;
        if (epub_url_member("", enc, sizeof enc)) return -1;
        if (strlen(href) + strlen(enc) >= sizeof href) return -1;
        strcat(href, enc);
        strcpy(label, "Contents");
    } else {
        if (epub_url_member(x->book.spine[i], enc, sizeof enc)) return -1;
        if (n + 2 + strlen(enc) >= sizeof href) return -1;
        memcpy(href, x->f->url, n); href[n] = '#'; href[n + 1] = '/'; href[n + 2] = 0;
        strcat(href, enc);
        if (x->book.labels[i][0]) { if (epub_html_escape(x->book.labels[i], strlen(x->book.labels[i]), label, sizeof label)) label[0] = 0; }
        else label[0] = 0;
    }
    {
        char link[EPUB_MAX_PATH * 3 + 300 + EPUB_MAX_TEXT * 2 + 16];
        long k = 0;
        const char *pre = i < 0 ? "" : (i == x->cur - 1 || i < x->cur ? "&lt; " : "");
        const char *post = i < 0 ? "" : (i > x->cur ? " &gt;" : "");
        const char *nm = label[0] ? label : (i < 0 ? "Contents" : (i < x->cur ? "Prev" : "Next"));
        k += nav_put(link + k, "<a href=\""); k += nav_put(link + k, href); k += nav_put(link + k, "\">");
        k += nav_put(link + k, pre); k += nav_put(link + k, nm); k += nav_put(link + k, post);
        k += nav_put(link + k, "</a>");
        if (*p + k >= end) return -1;
        memcpy(*p, link, k); *p += k;
    }
    return 0;
}

static void write_nav(Run *x, int header)
{
    char buf[1024], *p = buf, *end = buf + sizeof buf - 1;
    if (x->cur < 0 || !x->listing_only_spine) return;
    if (header) { memcpy(p, "<p>", 3); p += 3; }
    else { memcpy(p, "<hr><p>", 7); p += 7; }
    if (x->cur > 0) { if (nav_link(x, x->cur - 1, &p, end)) return; memcpy(p, " | ", 3); p += 3; }
    if (nav_link(x, -1, &p, end)) return;
    if (x->cur + 1 < x->book.count) { memcpy(p, " | ", 3); p += 3; if (nav_link(x, x->cur + 1, &p, end)) return; }
    memcpy(p, "</p>", 4); p += 4;
    if (header) { memcpy(p, "<hr>", 4); p += 4; }
    *p = 0;
    a_out(x, (const unsigned char *)buf, p - buf);
}

static int a_member(void *ref, const ArcEntry *e, const char *rest, int *fork)
{
    Run *x = ref;
    MillEntry m;
    x->f->rest = rest;
    x->f->forks = 0;
    if (x->collecting) return 0;    /* an internal read (the OPF): not a listing entry */
    memset(&m, 0, sizeof m);
    m.name = e->name;
    m.charset = e->charset == ARC_CP437 ? millCP437 : e->charset == ARC_MACROMAN ? millMacRoman : millLatin1;
    m.kind = e->kind == ARC_FOLDER ? millMemberFolder : e->kind == ARC_LINK ? millMemberLink : millMemberFile;
    m.size = e->size;
    m.packed = e->packed;
    m.modified = e->modified;
    m.mode = e->mode;
    m.comment = e->comment;
    m.pos = e->pos;
    if (x->host->Entry(x->f->ref, &m) != noErr) return 1;
    x->cur = -1;
    if (x->listing_only_spine)
        for (int i = 0; i < x->book.count; i++)
            if (!strcmp(x->book.spine[i], e->name)) { x->cur = i; break; }
    if (x->cur >= 0) write_nav(x, 1);
    if (x->f->forks) *fork = ARC_BOTH_FORKS;
    return 0;
}

static int a_out(void *ref, const unsigned char *p, long n)
{
    Run *x = ref;
    if (x->collecting) {
        long room = x->csize - x->clen;
        if (n > room) n = room;
        memcpy(x->cbuf + x->clen, p, n);
        x->clen += n;
        return 0;
    }
    return !x->host->Write((MillReqRef)x->f->ref, p, n);
}

static long a_read_at(void *ref, unsigned long at, unsigned char *p, long n)
{
    Run *x = ref;
    return x->host->ReadAt(x->f->ref, at, p, n);
}

static long a_size(void *ref) { Run *x = ref; return x->host->Size(x->f->ref); }

/* Read one member of the zip into buf (at most size bytes), through the same Run. */
static OSErr read_member(Run *x, const char *path, char *buf, long size, long *len)
{
    ArcRequest r;
    const char *rest = 0;
    void *d;
    int res, was = x->collecting;
    memset(&r, 0, sizeof r);
    r.path = path;
    r.open = 1;
    r.fork = ARC_DATA_FORK;
    x->collecting = 1;
    x->cbuf = buf; x->csize = size; x->clen = 0;
    d = 0;                  /* zip is only pulled: arc_begin returns NULL for it */
    res = arc_pull(ARC_ZIP, &x->h, &r, &rest);
    if (d) arc_end(d);
    *len = x->clen;
    x->collecting = was;
    switch (res) {
    case ARC_DONE: case ARC_STOPPED: return noErr;
    case ARC_NOT_FOUND: return fnfErr;
    case ARC_NO_MEMORY: return memFullErr;
    case ARC_READ: return ioErr;
    }
    return paramErr;
}

/* Parse the book's OPF (and its TOC) once; sets listing_only_spine. */
static void read_book(Run *x)
{
    char *buf = x->host->NewMem(8192);
    void *scratch = x->host->NewMem(EPUB_MAX_SPINE * 288);
    long len;
    char opf[EPUB_MAX_PATH], dir[EPUB_MAX_PATH];
    if (!buf || !scratch) { if (buf) x->host->FreeMem(buf); if (scratch) x->host->FreeMem(scratch); return; }
    if (!x->book_read) {
        x->book_read = 1;
        if (!read_member(x, "META-INF/container.xml", buf, 8192, &len) &&
            !epub_container(buf, len, opf, sizeof opf)) {
            const char *slash = strrchr(opf, '/');
            long d = slash ? slash + 1 - opf : 0;
            memcpy(dir, opf, d); dir[d] = 0;
            if (!read_member(x, opf, buf, 8192, &len) &&
                !epub_opf(buf, len, dir, &x->book, scratch) &&
                x->book.nav_href[0] &&
                !read_member(x, x->book.nav_href, buf, 8192, &len))
                epub_toc(buf, len, dir, &x->book);
            if (x->book.count > 0) x->listing_only_spine = 1;
        }
    }
    x->host->FreeMem(buf);
    x->host->FreeMem(scratch);
}

static Run *new_run(MillPlugIn *self, MillFormatParams *f)
{
    Run *x = self->host->NewMem(sizeof *x);
    long n;
    if (!x) return 0;
    memset(x, 0, sizeof *x);
    x->host = self->host;
    x->f = f;
    x->h.ref = x;
    x->h.alloc = a_alloc;
    x->h.release = a_release;
    x->h.entry = a_entry;
    x->h.out = a_out;
    x->h.member = a_member;
    gzhost_init(&x->gz, self->host, (MillReqRef)f->ref);
    x->h.gz = &x->gz.calls;
    if (f->seekable) { x->h.read_at = a_read_at; x->h.size = a_size; }
    n = strlen(f->path);
    x->r.open = n > 0 && f->path[n - 1] != '/';
    x->r.path = f->path;
    x->r.pos = f->pos;
    x->r.has_pos = f->hasPos;
    x->r.fork = ARC_DATA_FORK;
    x->cur = -1;
    return x;
}

static OSErr result(int r)
{
    switch (r) {
    case ARC_MORE: return noErr;
    case ARC_DONE: return millDone;
    case ARC_STOPPED: return millDone;
    case ARC_NOT_FOUND: return fnfErr;
    case ARC_NO_MEMORY: return memFullErr;
    case ARC_READ: return ioErr;
    }
    return paramErr;
}

static OSErr epub_format(MillPlugIn *self, short selector, MillFormatParams *f)
{
    Run *x = f->state;
    const char *rest;
    int r;
    switch (selector) {
    case millFormatBegin: {
        if (f->len < 4 || memcmp(f->data, "PK", 2)) { f->answer = millSaveOnly; return noErr; }
        if (!(x = new_run(self, f))) return memFullErr;
        f->state = x;
        f->answer = f->seekable ? millBrowseNow : millBrowseAfterSaving;
        f->pull = f->seekable;
        if (!f->seekable)
            strcpy(f->reason, "Save the book first: its contents are read from the end of the file.");
        return noErr;
    }
    case millFormatData:
        if (!x) return paramErr;
        x->f = f;               /* host calls (Write) go through the current run's ref */
        if (x->done) return millDone;
        if (!x->d && !(x->d = arc_begin(ARC_ZIP, &x->h, &x->r))) return memFullErr;
        r = arc_data(x->d, (const unsigned char *)f->data, f->len);
        if (r != ARC_MORE) { x->done = 1; if (x->cur >= 0) write_nav(x, 0); }
        return result(r);
    case millFormatPull: {
        if (!x) return paramErr;
        x->f = f;               /* ReadAt/Size go through the current call's ref */
        /* read the OPF now that the source can be read by parts: the listing can
           be just the spine's chapters, and chapters get their Prev/Next links;
           a book that can't be parsed lists whole and pages without them */
        read_book(x);
        r = arc_pull(ARC_ZIP, &x->h, &x->r, &rest);
        x->done = 1;
        if ((r == ARC_DONE || r == ARC_STOPPED) && x->cur >= 0) write_nav(x, 0);
        return r == ARC_DONE || r == ARC_STOPPED ? noErr : result(r);
    }
    case millFormatEnd:
        if (!x) return noErr;
        if (x->d) {
            if (!x->done && !f->cut) arc_data(x->d, (const unsigned char *)"", 0);
            arc_end(x->d);
        }
        self->host->FreeMem(x);
        f->state = NULL;
        return noErr;
    }
    return millUnknown;
}

static void epub_close(MillPlugIn *self) { self->host->FreeMem(self); }

MillPlugIn *PlugInNew(const MillHost *host, short resFile, MillInfo *info)
{
    Epub *me = host->NewMem(sizeof *me);
    MillFormat *f;
    (void)resFile;
    if (!me) return 0;
    me->methods.close = epub_close;
    me->methods.request = 0;
    me->methods.purge = 0;
    me->methods.format = epub_format;
    me->methods.font = 0;
    me->methods.gzOut = gzhost_out;
    me->base.methods = &me->methods;
    f = me->formats;
    f->key = "epub";
    f->heading = "EPUB";
    f->description = "EPUB e-books: browse the book's chapters, open one to read.";
    f->types = "application/epub+zip";
    f->extensions = "epub";
    f->fileTypes = "";
    f->gives = millGivesMembers;
    f->settingCount = 0;
    f->settings = 0;
    info->name = "epub";
    info->version = "1.0";
    info->copyright = "Copyright 2026 OneInAMillion Software";
    info->by = "OneInAMillion Software";
    info->description = "EPUB e-books: a contents listing, and chapters as pages.";
    info->flags = 0;
    info->protocolCount = 0;
    info->protocols = 0;
    info->formatCount = 1;
    info->formats = me->formats;
    return &me->base;
}
