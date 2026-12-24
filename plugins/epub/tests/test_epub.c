/* test_epub.c: host tests for epub.c, run against the fixture EPUB made by
   make_fixture.py: read its members with a tiny zip reader (the fixture's members
   are stored, not deflated), then check the container, OPF, and NCX parsing, URL
   encoding, and escaping. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../epub.h"

static int fails;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %d: %s\n", __LINE__, #cond); fails++; } } while (0)

/* ---- read a member of the fixture zip (stored or deflated, small) ---- */
static unsigned char *slurp(const char *path, long *len)
{
    FILE *f = fopen(path, "rb");
    unsigned char *b;
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc(*len);
    if (fread(b, 1, *len, f) != (size_t)*len) { fclose(f); free(b); return 0; }
    fclose(f);
    return b;
}

static int zip_member(const char *zip, const char *name, unsigned char *out, long out_size, long *out_len)
{
    /* find the central directory, then the entry, then the local header */
    long zlen;
    unsigned char *z = slurp(zip, &zlen);
    if (!z) return -1;
    long i, cd = -1;
    for (i = zlen - 22; i >= 0 && i >= zlen - 22 - 65536; i--)
        if (z[i] == 'P' && z[i + 1] == 'K' && z[i + 2] == 5 && z[i + 3] == 6) { cd = i; break; }
    if (cd < 0) { free(z); return -1; }
    long count = z[cd + 10] | z[cd + 11] << 8;
    long off = z[cd + 16] | z[cd + 17] << 8 | (long)z[cd + 18] << 16 | (long)z[cd + 19] << 24;
    long p = off;
    for (i = 0; i < count; i++) {
        if (memcmp(z + p, "PK\1\2", 4)) break;
        int method = z[p + 10] | z[p + 11] << 8;
        long usize = z[p + 24] | z[p + 25] << 8 | (long)z[p + 26] << 16 | (long)z[p + 27] << 24;
        int nlen = z[p + 28] | z[p + 29] << 8;
        int elen = z[p + 30] | z[p + 31] << 8;
        int clen = z[p + 32] | z[p + 33] << 8;
        if (nlen == (int)strlen(name) && !memcmp(z + p + 46, name, nlen)) {
            long lh = z[p + 42] | z[p + 43] << 8 | (long)z[p + 44] << 16 | (long)z[p + 45] << 24;
            if (memcmp(z + lh, "PK\3\4", 4)) { free(z); return -1; }
            int ln = z[lh + 26] | z[lh + 27] << 8;
            int le = z[lh + 28] | z[lh + 29] << 8;
            unsigned char *data = z + lh + 30 + ln + le;
            if (method != 0) { free(z); return -1; }   /* the fixture is stored */
            if (usize > out_size) { free(z); return -1; }
            memcpy(out, data, usize);
            *out_len = usize;
            free(z);
            return 0;
        }
        p += 46 + nlen + elen + clen;
    }
    free(z);
    return -1;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    char zip[300], path[300];
    unsigned char buf[16384];
    long len;
    EpubBook book;
    char out[EPUB_MAX_PATH * 3];

    snprintf(zip, sizeof zip, "%s/fixture.epub", dir);

    /* container.xml -> the OPF */
    snprintf(path, sizeof path, "%s/fixture.epub", dir);
    CHECK(zip_member(zip, "META-INF/container.xml", buf, sizeof buf, &len) == 0);
    buf[len] = 0;
    CHECK(epub_container((char *)buf, len, out, sizeof out) == 0);
    CHECK(!strcmp(out, "OEBPS/content.opf"));

    /* the OPF: title, author, spine, nav */
    CHECK(zip_member(zip, "OEBPS/content.opf", buf, sizeof buf, &len) == 0);
    buf[len] = 0;
    static char scratch[EPUB_MAX_SPINE * 288];
    CHECK(epub_opf((char *)buf, len, "OEBPS/", &book, scratch) == 0);
    CHECK(!strcmp(book.title, "Test & Tonic"));       /* entity decoded */
    CHECK(!strcmp(book.author, "Jane Austen"));
    CHECK(book.count == 3);
    CHECK(!strcmp(book.spine[0], "OEBPS/ch1.xhtml"));
    CHECK(!strcmp(book.spine[2], "OEBPS/sub/ch3.xhtml"));   /* manifest href resolved */
    CHECK(!strcmp(book.nav_href, "OEBPS/toc.ncx"));

    /* the NCX: labels onto the spine */
    CHECK(zip_member(zip, "OEBPS/toc.ncx", buf, sizeof buf, &len) == 0);
    buf[len] = 0;
    CHECK(epub_toc((char *)buf, len, "OEBPS/", &book) == 0);
    CHECK(!strcmp(book.labels[0], "Chapter One"));
    CHECK(!strcmp(book.labels[2], "The Last <Chapter>"));  /* entity decoded */

    /* resolving hrefs */
    CHECK(epub_resolve("OEBPS/", "ch1.xhtml", out, sizeof out) == 0 && !strcmp(out, "OEBPS/ch1.xhtml"));
    CHECK(epub_resolve("OEBPS/sub/", "../ch2.xhtml", out, sizeof out) == 0 && !strcmp(out, "OEBPS/ch2.xhtml"));
    CHECK(epub_resolve("", "/OEBPS/ch1.xhtml", out, sizeof out) == 0 && !strcmp(out, "OEBPS/ch1.xhtml"));
    CHECK(epub_resolve("OEBPS/", "ch1.xhtml#frag", out, sizeof out) == 0 && !strcmp(out, "OEBPS/ch1.xhtml"));

    /* URL member encoding */
    CHECK(epub_url_member("OEBPS/ch1.xhtml", out, sizeof out) == 0 && !strcmp(out, "OEBPS/ch1.xhtml"));
    CHECK(epub_url_member("OEBPS/a b#c%.xhtml", out, sizeof out) == 0 && !strcmp(out, "OEBPS/a%20b%23c%25.xhtml"));

    /* HTML escaping */
    CHECK(epub_html_escape("a<b>&\"c", 7, out, sizeof out) == 0 && !strcmp(out, "a&lt;b&gt;&amp;&quot;c"));

    if (fails) { printf("%d of the checks failed\n", fails); return 1; }
    printf("epub: all passed\n");
    return 0;
}
