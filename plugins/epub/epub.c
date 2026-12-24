/* epub.c: see epub.h. A small XML reader for the OPF, container.xml, NCX and nav:
   tags are matched by local name (after any "prefix:"), attributes by name, text
   between tags is entity-decoded. No allocation: everything lands in the caller's
   EpubBook or buffers. */
#include <string.h>
#include "epub.h"

/* ---- a cursor over the XML ---- */
typedef struct { const char *p, *end; } Cur;

static int is_ws(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static int is_name(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ':' || c == '.'; }

/* The next tag: its start (the '<'), its local name (after ':'), and the end (past
   '>'). Returns 0 at the end or on nothing. Skips <?...?> and <!...> and text. */
static int next_tag(Cur *c, const char **tag, const char **name, long *nlen, const char **tag_end, int *closing)
{
    while (c->p < c->end) {
        if (*c->p != '<') { c->p++; continue; }
        if (c->p + 1 < c->end && (c->p[1] == '?' || c->p[1] == '!')) {
            const char *e = memchr(c->p, '>', c->end - c->p);
            if (!e) { c->p = c->end; return 0; }
            c->p = e + 1;
            continue;
        }
        *tag = c->p;
        c->p++;
        *closing = c->p < c->end && *c->p == '/';
        if (*closing) c->p++;
        const char *s = c->p;
        while (c->p < c->end && is_name(*c->p)) c->p++;
        const char *colon = memchr(s, ':', c->p - s);
        *name = colon ? colon + 1 : s;
        *nlen = c->p - *name;
        while (c->p < c->end && *c->p != '>' && !(*c->p == '/' && c->p + 1 < c->end && c->p[1] == '>')) c->p++;
        if (c->p < c->end) c->p++;
        *tag_end = c->p;
        return 1;
    }
    return 0;
}

/* The attribute name in the tag [tag, tag_end): its value in out. 0 found, -1 not. */
static int tag_attr(const char *tag, const char *tag_end, const char *name, char *out, long size)
{
    long nlen = strlen(name);
    const char *p = tag;
    while (p < tag_end) {
        while (p < tag_end && is_ws(*p)) p++;
        const char *s = p;
        while (p < tag_end && is_name(*p)) p++;
        long alen = p - s;
        while (p < tag_end && is_ws(*p)) p++;
        if (alen == 0 && p < tag_end && *p != '=') { p++; continue; }   /* '/', '>', ... */
        if (p < tag_end && *p == '=') {
            p++;
            while (p < tag_end && is_ws(*p)) p++;
            char q = 0;
            if (p < tag_end && (*p == '"' || *p == '\'')) { q = *p; p++; }
            const char *vs = p;
            while (p < tag_end && (q ? *p != q : !is_ws(*p) && *p != '>')) p++;
            if (alen == nlen && !memcmp(s, name, nlen)) {
                long n = p - vs < size - 1 ? p - vs : size - 1;
                memcpy(out, vs, n); out[n] = 0;
                return 0;
            }
            if (q && p < tag_end) p++;
        }
    }
    return -1;
}

/* The text between here and the next tag, entity-decoded, whitespace-trimmed. */
static long tag_text(Cur *c, char *out, long size)
{
    const char *s = c->p;
    const char *e = c->p;
    while (e < c->end && *e != '<') e++;
    while (s < e && is_ws(*s)) s++;
    while (e > s && is_ws(e[-1])) e--;
    long n = e - s < size - 1 ? e - s : size - 1;
    long o = 0;
    for (long i = 0; i < n; i++) {
        if (s[i] == '&') {
            const char *semi = memchr(s + i, ';', n - i);
            if (semi && semi - (s + i) <= 10) {
                long l = semi - (s + i) - 1;
                if (l == 3 && !memcmp(s + i + 1, "amp", 3)) { if (o + 1 < size) out[o++] = '&'; }
                else if (l == 2 && !memcmp(s + i + 1, "lt", 2)) { if (o + 1 < size) out[o++] = '<'; }
                else if (l == 2 && !memcmp(s + i + 1, "gt", 2)) { if (o + 1 < size) out[o++] = '>'; }
                else if (l == 4 && !memcmp(s + i + 1, "quot", 4)) { if (o + 1 < size) out[o++] = '"'; }
                else if (l >= 2 && s[i + 1] == '#') {
                    long v = 0;
                    if (s[i + 2] == 'x' || s[i + 2] == 'X') { for (long k = 3; k <= l; k++) { char h = s[i + k]; v = v * 16 + (h <= '9' ? h - '0' : (h | 32) - 'a' + 10); } }
                    else { for (long k = 2; k <= l; k++) v = v * 10 + s[i + k] - '0'; }
                    if (v > 0 && v < 256 && o + 1 < size) out[o++] = (char)v;
                }
                i = semi - s;
                continue;
            }
        }
        if (o + 1 < size) out[o++] = s[i];
    }
    out[o] = 0;
    c->p = e;
    return o;
}

int epub_resolve(const char *dir, const char *href, char *out, long size)
{
    char h[EPUB_MAX_PATH];
    long n = 0;
    while (href[n] && href[n] != '#' && href[n] != '?' && n < EPUB_MAX_PATH - 1) { h[n] = href[n]; n++; }
    h[n] = 0;
    if (h[0] == '/') {   /* from the archive's root */
        if (n >= size) return -1;
        memcpy(out, h + 1, n); out[n] = 0;
        return 0;
    }
    long d = strlen(dir), o = d;
    if (d + n >= size) return -1;
    memcpy(out, dir, d);
    long i = 0;
    while (i < n) {
        long j = i;
        while (j < n && h[j] != '/') j++;
        if (j - i == 2 && h[i] == '.' && h[i + 1] == '.') {
            if (o > 0) o--;                              /* drop the dir's trailing '/' */
            while (o > 0 && out[o - 1] != '/') o--;      /* ... and its last folder */
        } else if (j - i == 1 && h[i] == '.') {
            /* skip */
        } else {
            if (o + (j - i) + 1 >= size) return -1;
            memcpy(out + o, h + i, j - i); o += j - i;
            if (j < n) out[o++] = '/';
        }
        i = j + 1;
    }
    out[o] = 0;
    return 0;
}

int epub_url_member(const char *path, char *out, long size)
{
    static const char hexd[] = "0123456789ABCDEF";
    long o = 0;
    for (long i = 0; path[i]; i++) {
        unsigned char ch = (unsigned char)path[i];
        if (ch <= ' ' || ch >= 127 || strchr("%#?\"<>&", ch)) {
            if (o + 3 >= size) return -1;
            out[o++] = '%'; out[o++] = hexd[ch >> 4]; out[o++] = hexd[ch & 15];
        } else {
            if (o + 1 >= size) return -1;
            out[o++] = (char)ch;
        }
    }
    out[o] = 0;
    return 0;
}

int epub_html_escape(const char *in, long len, char *out, long size)
{
    long o = 0;
    for (long i = 0; i < len; i++) {
        const char *r = 0;
        switch (in[i]) {
        case '&': r = "&amp;"; break;
        case '<': r = "&lt;"; break;
        case '>': r = "&gt;"; break;
        case '"': r = "&quot;"; break;
        }
        if (r) {
            long rl = strlen(r);
            if (o + rl >= size) return -1;
            memcpy(out + o, r, rl); o += rl;
        } else {
            if (o + 1 >= size) return -1;
            out[o++] = in[i];
        }
    }
    out[o] = 0;
    return 0;
}

int epub_container(const char *xml, long len, char *out, long size)
{
    Cur c = { xml, xml + len };
    const char *tag, *name, *te;
    long nl;
    int closing;
    while (next_tag(&c, &tag, &name, &nl, &te, &closing)) {
        if (nl == 8 && !memcmp(name, "rootfile", 8)) {
            if (!tag_attr(tag, te, "full-path", out, size)) return 0;
        }
    }
    return -1;
}

/* One manifest item: id, href, media-type */
typedef struct { char id[64], href[EPUB_MAX_PATH], type[64]; } Item;

int epub_opf(const char *xml, long len, const char *opf_dir, EpubBook *book, void *scratch)
{
    Cur c = { xml, xml + len };
    const char *tag, *name, *te;
    long nl;
    int closing;
    Item *items = scratch;      /* the manifest items: caller's heap, too big for a plug-in stack */
    int nitems = 0;
    if (!items) return -1;
    char nav_href[EPUB_MAX_PATH] = "";   /* EPUB 3: the nav document */
    char ncx_id[64] = "";              /* EPUB 2: the NCX's manifest id */

    memset(book, 0, sizeof *book);
    /* pass 1: metadata (title, creator), manifest items, spine */
    while (next_tag(&c, &tag, &name, &nl, &te, &closing)) {
        if (nl == 4 && !memcmp(name, "item", 4)) {
            Item it;
            memset(&it, 0, sizeof it);
            if (tag_attr(tag, te, "id", it.id, sizeof it.id)) continue;
            if (tag_attr(tag, te, "href", it.href, sizeof it.href)) continue;
            tag_attr(tag, te, "media-type", it.type, sizeof it.type);
            if (nitems < EPUB_MAX_SPINE) items[nitems++] = it;
            {
                char props[64];
                if (!nav_href[0] && !tag_attr(tag, te, "properties", props, sizeof props) && strstr(props, "nav"))
                    { if (epub_resolve(opf_dir, it.href, nav_href, sizeof nav_href)) nav_href[0] = 0; }
            }
            continue;
        }
        if (nl == 5 && !memcmp(name, "spine", 5)) {
            char toc[64];
            if (!tag_attr(tag, te, "toc", toc, sizeof toc)) strcpy(ncx_id, toc);
            continue;
        }
        if (nl == 7 && !memcmp(name, "itemref", 7)) {
            char idref[64];
            if (tag_attr(tag, te, "idref", idref, sizeof idref)) continue;
            if (book->count >= EPUB_MAX_SPINE) return -1;
            for (int i = 0; i < nitems; i++) {
                if (!strcmp(items[i].id, idref)) {
                    if (epub_resolve(opf_dir, items[i].href, book->spine[book->count], EPUB_MAX_PATH)) return -1;
                    book->count++;
                    break;
                }
            }
            continue;
        }
        if (!closing && nl == 5 && !memcmp(name, "title", 5)) { tag_text(&c, book->title, sizeof book->title); continue; }
        if (!closing && nl == 7 && !memcmp(name, "creator", 7)) { tag_text(&c, book->author, sizeof book->author); continue; }
    }
    if (!book->count) return -1;
    book->nav_href[0] = 0;
    if (nav_href[0]) { if (epub_resolve(opf_dir, nav_href, book->nav_href, sizeof book->nav_href)) book->nav_href[0] = 0; }
    if (ncx_id[0]) {
        for (int i = 0; i < nitems; i++)
            if (!strcmp(items[i].id, ncx_id)) {
                if (epub_resolve(opf_dir, items[i].href, book->nav_href, sizeof book->nav_href)) book->nav_href[0] = 0;
                break;
            }
    }
    return 0;
}

int epub_toc(const char *xml, long len, const char *opf_dir, EpubBook *book)
{
    Cur c = { xml, xml + len };
    const char *tag, *name, *te;
    long nl;
    int closing;
    int found = 0;
    /* EPUB 2 NCX: <navPoint><navLabel><text>LABEL</text></navLabel><content src="HREF"/>
       EPUB 3 nav: <li><a href="HREF">LABEL</a></li> */
    char pending_label[EPUB_MAX_TEXT] = "";
    char pending_href[EPUB_MAX_PATH] = "";
    int in_navlabel = 0;
    while (next_tag(&c, &tag, &name, &nl, &te, &closing)) {
        if (!closing && nl == 8 && !memcmp(name, "navLabel", 8)) { in_navlabel = 1; pending_label[0] = 0; continue; }
        if (closing && nl == 8 && !memcmp(name, "navLabel", 8)) { in_navlabel = 0; continue; }
        if (in_navlabel && !closing && nl == 4 && !memcmp(name, "text", 4)) {
            tag_text(&c, pending_label, sizeof pending_label);
            continue;
        }
        if (!closing && nl == 7 && !memcmp(name, "content", 7)) {
            if (!tag_attr(tag, te, "src", pending_href, sizeof pending_href)) {
                char full[EPUB_MAX_PATH];
                if (!epub_resolve(opf_dir, pending_href, full, sizeof full)) {
                    for (int i = 0; i < book->count; i++)
                        if (!strcmp(book->spine[i], full)) {
                            strncpy(book->labels[i], pending_label, EPUB_MAX_TEXT - 1);
                            book->labels[i][EPUB_MAX_TEXT - 1] = 0;
                            found = 1;
                            break;
                        }
                }
            }
            continue;
        }
        if (!closing && nl == 1 && !memcmp(name, "a", 1)) {
            if (!tag_attr(tag, te, "href", pending_href, sizeof pending_href)) {
                char full[EPUB_MAX_PATH];
                if (!epub_resolve(opf_dir, pending_href, full, sizeof full)) {
                    tag_text(&c, pending_label, sizeof pending_label);
                    for (int i = 0; i < book->count; i++)
                        if (!strcmp(book->spine[i], full)) {
                            strncpy(book->labels[i], pending_label, EPUB_MAX_TEXT - 1);
                            book->labels[i][EPUB_MAX_TEXT - 1] = 0;
                            found = 1;
                            break;
                        }
                }
            }
            continue;
        }
    }
    return found ? 0 : -1;
}
