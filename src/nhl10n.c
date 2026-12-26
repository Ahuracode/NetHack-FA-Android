/* NetHack-FA 5.0.0	nhl10n.c	message catalog (localization) layer */
/* Copyright (c) NetHack-FA contributors, 2026.                         */
/* NetHack may be freely redistributed.  See license for details.       */

/*
 * See include/nhl10n.h for the contract.  This file is self-contained:
 * it reads standard GNU .mo catalogs itself (no libintl), builds an
 * FNV-1a open-addressing hash index, and validates every string it hands
 * out.  When NH_L10N is not defined the translation unit is empty.
 *
 * Building with -DNHL10N_STANDALONE compiles it without hack.h, for the
 * unit test in tools/l10n/test_nhl10n.c.
 */

#include <stdarg.h>
#ifdef NHL10N_STANDALONE
#ifndef NH_L10N
#define NH_L10N
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nhl10n.h"
#define nhl_alloc(n) malloc(n)
#define nhl_free(p) free(p)
#define nhl_getenv(s) getenv(s)
#else
#include "hack.h"
#include "dlb.h"
#include "nhl10n.h"
#define nhl_alloc(n) ((void *) alloc((unsigned) (n)))
#define nhl_free(p) free((genericptr_t) (p))
#define nhl_getenv(s) nh_getenv(s)
#endif

#ifdef NH_L10N

typedef unsigned int nhl_u32;

#define MO_MAGIC 0x950412deU
#define MO_MAGIC_SWAPPED 0xde120495U
#define NHL_MAX_ENTRIES 1000000U
#define NHL_MAX_ARGS 32

#define FMT_UNKNOWN 0
#define FMT_OK 1
#define FMT_BAD 2

struct nhl_entry {
    const char *id;     /* msgid (possibly "ctx\004msgid") */
    const char *str;    /* translation, NUL terminated, valid UTF-8 */
    unsigned char fmt;  /* FMT_* cache for nhl10n_fmt() */
};

static struct {
    unsigned char *data;
    unsigned long size;
    struct nhl_entry *ents;
    nhl_u32 nents;
    nhl_u32 *slots;     /* index+1 into ents, 0 = empty */
    nhl_u32 mask;
    int state;          /* 0 = not tried, 1 = loaded, -1 = disabled */
    int tried_early;
    long n_loaded, n_bad_utf8, n_bad_fmt;
    char lang[16];
} cat;

/* format index for fm_lookup() (composed text), built on first use */
#define NHL_FMT_BUCKETS 4096U
#define NHL_FMBUF 512
static nhl_u32 *fm_head, *fm_next; /* index+1 chains, 0 = end */
static int fm_built;

static nhl_u32
fnv1a(const char *s)
{
    nhl_u32 h = 2166136261U;

    while (*s) {
        h ^= (unsigned char) *s++;
        h *= 16777619U;
    }
    return h;
}

/* strict UTF-8 validation: no overlongs, no surrogates, max U+10FFFF */
int
nhl10n_utf8_valid(const char *s, unsigned long len)
{
    const unsigned char *p = (const unsigned char *) s,
                        *e = (const unsigned char *) s + len;

    while (p < e) {
        unsigned c = *p;
        int n;
        unsigned long cp;

        if (c < 0x80) {
            p++;
            continue;
        } else if (c >= 0xC2 && c <= 0xDF) {
            n = 1, cp = c & 0x1F;
        } else if (c >= 0xE0 && c <= 0xEF) {
            n = 2, cp = c & 0x0F;
        } else if (c >= 0xF0 && c <= 0xF4) {
            n = 3, cp = c & 0x07;
        } else {
            return 0;
        }
        if (e - p <= n)
            return 0;
        p++;
        while (n-- > 0) {
            if ((*p & 0xC0) != 0x80)
                return 0;
            cp = (cp << 6) | (*p++ & 0x3F);
        }
        if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF
            || (c == 0xE0 && cp < 0x800) || (c == 0xF0 && cp < 0x10000))
            return 0;
    }
    return 1;
}

/*
 * Parse the argument signature of a printf format.  Each consumed argument
 * gets a class code: 'i' int, 'l' long, 'L' long long, 'z' size_t,
 * 'j' intmax, 't' ptrdiff, 'h' (promoted short/char, treated as int),
 * 'd' double, 'D' long double, 's' string, 'p' pointer.
 * Returns the argument count, or -1 if the format is unusable
 * (%n, mixed positional/sequential, gaps, conflicting positional types,
 * or more than NHL_MAX_ARGS arguments).
 */
static int
fmt_signature(const char *f, char sig[NHL_MAX_ARGS])
{
    int nseq = 0, maxpos = 0, positional = -1;
    char pos_sig[NHL_MAX_ARGS];
    int i;

    for (i = 0; i < NHL_MAX_ARGS; i++)
        pos_sig[i] = 0;
    while (*f) {
        int pos = 0, nstar = 0;
        char lenmod = 0, cls;

        if (*f++ != '%')
            continue;
        if (*f == '%') {
            f++;
            continue;
        }
        /* optional n$ */
        {
            const char *q = f;
            int v = 0;

            while (*q >= '0' && *q <= '9')
                v = v * 10 + (*q++ - '0');
            if (*q == '$' && v > 0) {
                pos = v;
                f = q + 1;
            }
        }
        while (*f && strchr("-+ #0'", *f))
            f++;
        if (*f == '*')
            nstar++, f++;
        else
            while (*f >= '0' && *f <= '9')
                f++;
        if (*f == '.') {
            f++;
            if (*f == '*')
                nstar++, f++;
            else
                while (*f >= '0' && *f <= '9')
                    f++;
        }
        if (*f == 'h') {
            lenmod = 'h', f++;
            if (*f == 'h')
                f++;
        } else if (*f == 'l') {
            lenmod = 'l', f++;
            if (*f == 'l')
                lenmod = 'L', f++;
        } else if (*f == 'L' || *f == 'z' || *f == 'j' || *f == 't') {
            lenmod = *f++;
        }
        switch (*f) {
        case 'd': case 'i': case 'o': case 'u': case 'x': case 'X':
            cls = (lenmod == 0 || lenmod == 'h') ? 'i' : lenmod;
            break;
        case 'c':
            cls = 'i';
            break;
        case 'e': case 'E': case 'f': case 'F': case 'g': case 'G':
        case 'a': case 'A':
            cls = (lenmod == 'L') ? 'D' : 'd';
            break;
        case 's':
            cls = 's';
            break;
        case 'p':
            cls = 'p';
            break;
        default: /* includes %n, which we never allow, and garbage */
            return -1;
        }
        f++;
        if (pos) {
            if (positional == 0 || nstar)
                return -1;
            positional = 1;
            if (pos > NHL_MAX_ARGS)
                return -1;
            if (pos_sig[pos - 1] && pos_sig[pos - 1] != cls)
                return -1;
            pos_sig[pos - 1] = cls;
            if (pos > maxpos)
                maxpos = pos;
        } else {
            if (positional == 1)
                return -1;
            positional = 0;
            if (nseq + nstar + 1 > NHL_MAX_ARGS)
                return -1;
            while (nstar-- > 0)
                sig[nseq++] = 'i';
            sig[nseq++] = cls;
        }
    }
    if (positional == 1) {
        for (i = 0; i < maxpos; i++) {
            if (!pos_sig[i])
                return -1; /* gap */
            sig[i] = pos_sig[i];
        }
        return maxpos;
    }
    return nseq;
}

/* 1 if 'trans' consumes exactly the same printf arguments as 'orig' */
int
nhl10n_formats_compatible(const char *orig, const char *trans)
{
    char s1[NHL_MAX_ARGS], s2[NHL_MAX_ARGS];
    int n1 = fmt_signature(orig, s1), n2 = fmt_signature(trans, s2);

    if (n1 < 0 || n2 < 0 || n1 != n2)
        return 0;
    return !memcmp(s1, s2, (size_t) n1);
}

/*
 * NetHack-FA: a text built from a fixed sentence and a key or a few keys
 * (the tutorial's engravings: "Close the door with 'c'", "Move around
 * with h j k l") is looked up as its template, with the variable part
 * as %s: first the part between the first pair of single quotes, then
 * everything after the last " with ".  Returns the filled translation in
 * buf, or NULL.
 */
const char *
nhl10n_lookup_tmpl(const char *s, char *buf, size_t bufsz)
{
    char key[512], var[128];
    const char *q1, *q2, *t, *pct;
    size_t pl;

    if (!s || !buf || bufsz < 2 || strlen(s) >= sizeof key - 4)
        return 0;
    var[0] = '\0';
    t = 0;
    if ((q1 = strchr(s, '\'')) != 0 && (q2 = strchr(q1 + 1, '\'')) != 0
        && q2 - q1 - 1 > 0 && (size_t) (q2 - q1 - 1) < sizeof var) {
        pl = (size_t) (q1 - s) + 1;
        (void) memcpy(key, s, pl);
        (void) strcpy(key + pl, "%s");
        (void) strcat(key, q2);
        (void) memcpy(var, q1 + 1, (size_t) (q2 - q1 - 1));
        var[q2 - q1 - 1] = '\0';
        t = nhl10n_lookup(key);
    }
    if (!t) {
        const char *w = 0, *p = s;

        while ((p = strstr(p, " with ")) != 0)
            w = p, p++;
        if (w && strlen(w + 6) < sizeof var && w[6]) {
            pl = (size_t) (w - s) + 6;
            (void) memcpy(key, s, pl);
            (void) strcpy(key + pl, "%s");
            (void) strcpy(var, w + 6);
            t = nhl10n_lookup(key);
        }
    }
    if (!t || !*t || !(pct = strstr(t, "%s")) || strstr(pct + 2, "%"))
        return 0;
    (void) snprintf(buf, bufsz, "%.*s%s%s", (int) (pct - t), t, var,
                    pct + 2);
    return buf;
}

/*
 * NetHack-FA: printf with a translated format whose plain-English string
 * arguments are translated too.  Messages such as "It's %s." get literal
 * English pieces ("a wall", "solid stone", "floor") as arguments; each
 * %s argument that is pure ASCII and has a catalog entry of its own is
 * replaced by its translation.  'orig' is the English format, 'trans'
 * the translation (already checked with nhl10n_formats_compatible).
 * Returns the length written, or -1 (then the caller formats as usual).
 */
union nhl_arg {
    int i;
    long l;
    long long ll;
    size_t z;
    double d;
    long double ld;
    const char *s;
    void *p;
};

static int
nhl_ascii_word(const char *s)
{
    int letters = 0;

    if (!s || !*s || strlen(s) > 200)
        return 0;
    for (; *s; s++) {
        if ((unsigned char) *s >= 0x80)
            return 0;
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z'))
            letters++;
    }
    return letters >= 2;
}

/* one conversion spec starting at f (just after '%'); copies it (without
   any "N$") into spec, sets *pos (0 if none) and *conv and *lenmod;
   returns pointer just past it, or NULL */
static const char *
nhl_spec(const char *f, char *spec, size_t specsz, int *pos, char *lenmod,
         char *conv)
{
    const char *q = f, *start;
    size_t k = 1;
    int v = 0;

    *pos = 0, *lenmod = 0;
    while (*q >= '0' && *q <= '9')
        v = v * 10 + (*q++ - '0');
    if (*q == '$' && v > 0)
        *pos = v, f = q + 1;
    start = f;
    while (*f && strchr("-+ #0'", *f))
        f++;
    if (*f == '*')
        return 0;
    while (*f >= '0' && *f <= '9')
        f++;
    if (*f == '.') {
        f++;
        if (*f == '*')
            return 0;
        while (*f >= '0' && *f <= '9')
            f++;
    }
    if (*f == 'h') {
        *lenmod = 'h', f++;
        if (*f == 'h')
            f++;
    } else if (*f == 'l') {
        *lenmod = 'l', f++;
        if (*f == 'l')
            *lenmod = 'L', f++;
    } else if (*f == 'L' || *f == 'z' || *f == 'j' || *f == 't') {
        *lenmod = (*f == 'L') ? 'D' : *f;
        f++;
    }
    if (!*f || !strchr("diouxXceEfFgGaAsp", *f))
        return 0;
    *conv = *f++;
    spec[0] = '%';
    while (start < f && k + 1 < specsz)
        spec[k++] = *start++;
    spec[k] = '\0';
    return f;
}

static const char *fm_piece_tr(const char *);

int
nhl10n_vformat_tr(char *out, size_t outsz, const char *orig,
                  const char *trans, va_list ap)
{
    union nhl_arg args[NHL_MAX_ARGS];
    char kinds[NHL_MAX_ARGS], spec[32], lm, cv;
    static char tbuf[4][512];
    const char *f;
    int n = 0, pos, i;
    size_t o = 0;

    if (!out || outsz < 2)
        return -1;
    /* collect the arguments in the English order */
    for (f = orig; *f; ) {
        if (*f++ != '%')
            continue;
        if (*f == '%') {
            f++;
            continue;
        }
        if (!(f = nhl_spec(f, spec, sizeof spec, &pos, &lm, &cv)) || pos
            || n >= NHL_MAX_ARGS)
            return -1;
        switch (cv) {
        case 's':
            args[n].s = va_arg(ap, const char *);
            kinds[n] = 's';
            if (nhl_ascii_word(args[n].s)) {
                const char *t = nhl10n_lookup(args[n].s);

                if (t && *t)
                    args[n].s = t;
                else if ((t = fm_piece_tr(args[n].s)) != 0)
                    args[n].s = t; /* "an arrow trap" */
                else if ((t = nhl10n_lookup_tmpl(args[n].s,
                                                 tbuf[n & 3],
                                                 sizeof tbuf[0])) != 0)
                    args[n].s = t;
            }
            break;
        case 'p':
            args[n].p = va_arg(ap, void *), kinds[n] = 'p';
            break;
        case 'e': case 'E': case 'f': case 'F': case 'g': case 'G':
        case 'a': case 'A':
            if (lm == 'D')
                args[n].ld = va_arg(ap, long double), kinds[n] = 'D';
            else
                args[n].d = va_arg(ap, double), kinds[n] = 'd';
            break;
        default:
            if (lm == 'l')
                args[n].l = va_arg(ap, long), kinds[n] = 'l';
            else if (lm == 'L' || lm == 'j')
                args[n].ll = va_arg(ap, long long), kinds[n] = 'L';
            else if (lm == 'z' || lm == 't')
                args[n].z = va_arg(ap, size_t), kinds[n] = 'z';
            else
                args[n].i = va_arg(ap, int), kinds[n] = 'i';
            break;
        }
        n++;
    }
    /* write the translation */
    i = 0;
    for (f = trans; *f && o + 1 < outsz; ) {
        int w;

        if (*f != '%') {
            out[o++] = *f++;
            continue;
        }
        f++;
        if (*f == '%') {
            out[o++] = '%', f++;
            continue;
        }
        if (!(f = nhl_spec(f, spec, sizeof spec, &pos, &lm, &cv)))
            return -1;
        {
            int a = pos ? pos - 1 : i++;

            if (a < 0 || a >= n)
                return -1;
            switch (kinds[a]) {
            case 's': w = snprintf(out + o, outsz - o, spec, args[a].s); break;
            case 'p': w = snprintf(out + o, outsz - o, spec, args[a].p); break;
            case 'd': w = snprintf(out + o, outsz - o, spec, args[a].d); break;
            case 'D': w = snprintf(out + o, outsz - o, spec, args[a].ld); break;
            case 'l': w = snprintf(out + o, outsz - o, spec, args[a].l); break;
            case 'L': w = snprintf(out + o, outsz - o, spec, args[a].ll); break;
            case 'z': w = snprintf(out + o, outsz - o, spec, args[a].z); break;
            default: w = snprintf(out + o, outsz - o, spec, args[a].i); break;
            }
        }
        if (w < 0)
            return -1;
        o += (size_t) w;
        if (o >= outsz)
            o = outsz - 1;
    }
    out[o] = '\0';
    return (int) o;
}

void
nhl10n_unload(void)
{
    if (cat.slots)
        nhl_free(cat.slots);
    if (cat.ents)
        nhl_free(cat.ents);
    if (cat.data)
        nhl_free(cat.data);
    if (fm_head)
        nhl_free(fm_head);
    if (fm_next)
        nhl_free(fm_next);
    fm_head = fm_next = 0;
    fm_built = 0;
    cat.slots = 0;
    cat.ents = 0;
    cat.data = 0;
    cat.size = 0;
    cat.nents = 0;
    cat.mask = 0;
    cat.n_loaded = cat.n_bad_utf8 = cat.n_bad_fmt = 0;
}

static nhl_u32
rd32(const unsigned char *p, int swapped)
{
    if (swapped)
        return ((nhl_u32) p[0] << 24) | ((nhl_u32) p[1] << 16)
               | ((nhl_u32) p[2] << 8) | (nhl_u32) p[3];
    return ((nhl_u32) p[3] << 24) | ((nhl_u32) p[2] << 16)
           | ((nhl_u32) p[1] << 8) | (nhl_u32) p[0];
}

/* fetch string #i of a .mo table; NULL if out of bounds/unterminated */
static const char *
mo_string(nhl_u32 tableoff, nhl_u32 i, int swapped, nhl_u32 *lenp)
{
    unsigned long eoff = (unsigned long) tableoff + 8UL * i, off, len;

    if (eoff + 8 > cat.size)
        return 0;
    len = rd32(cat.data + eoff, swapped);
    off = rd32(cat.data + eoff + 4, swapped);
    if (off >= cat.size || len >= cat.size - off)
        return 0;
    if (cat.data[off + len] != '\0')
        return 0;
    if (lenp)
        *lenp = (nhl_u32) len;
    return (const char *) cat.data + off;
}

/* returns number of usable entries, or -1 on error (catalog unloaded) */
int
nhl10n_load_file(const char *path)
{
    FILE *fp;
    long sz;
    nhl_u32 magic, n, ooff, toff, i, nslots;
    int swapped;

    nhl10n_unload();
    if (!path || !(fp = fopen(path, "rb")))
        return -1;
    if (fseek(fp, 0L, SEEK_END) != 0 || (sz = ftell(fp)) < 28
        || fseek(fp, 0L, SEEK_SET) != 0 || sz > 64L * 1024L * 1024L) {
        (void) fclose(fp);
        return -1;
    }
    cat.data = (unsigned char *) nhl_alloc((unsigned long) sz + 1);
    if (!cat.data || fread(cat.data, 1, (size_t) sz, fp) != (size_t) sz) {
        (void) fclose(fp);
        nhl10n_unload();
        return -1;
    }
    (void) fclose(fp);
    cat.size = (unsigned long) sz;
    cat.data[sz] = '\0';

    magic = rd32(cat.data, 0);
    if (magic == MO_MAGIC)
        swapped = 0;
    else if (magic == MO_MAGIC_SWAPPED)
        swapped = 1;
    else {
        nhl10n_unload();
        return -1;
    }
    if ((rd32(cat.data + 4, swapped) >> 16) > 1) { /* major revision 0/1 */
        nhl10n_unload();
        return -1;
    }
    n = rd32(cat.data + 8, swapped);
    ooff = rd32(cat.data + 12, swapped);
    toff = rd32(cat.data + 16, swapped);
    if (n > NHL_MAX_ENTRIES) {
        nhl10n_unload();
        return -1;
    }
    for (nslots = 16; nslots < 2 * n + 1; nslots <<= 1)
        ;
    cat.ents = (struct nhl_entry *) nhl_alloc(
                                (unsigned long) (n ? n : 1) * sizeof *cat.ents);
    cat.slots = (nhl_u32 *) nhl_alloc((unsigned long) nslots * sizeof (nhl_u32));
    if (!cat.ents || !cat.slots) {
        nhl10n_unload();
        return -1;
    }
    (void) memset(cat.slots, 0, nslots * sizeof (nhl_u32));
    cat.mask = nslots - 1;

    for (i = 0; i < n; i++) {
        nhl_u32 idlen, trlen, h;
        const char *id = mo_string(ooff, i, swapped, &idlen),
                   *tr = mo_string(toff, i, swapped, &trlen);

        if (!id || !tr) {
            nhl10n_unload();
            return -1; /* corrupt catalog: refuse it entirely */
        }
        if (!*id || !*tr)
            continue; /* header entry or untranslated */
        /* plural entries: use the singular translation only (the msgid
           part before the NUL is what we compare against) */
        if (!nhl10n_utf8_valid(tr, (unsigned long) strlen(tr))
            || !nhl10n_utf8_valid(id, (unsigned long) strlen(id))) {
            cat.n_bad_utf8++;
            continue;
        }
        cat.ents[cat.nents].id = id;
        cat.ents[cat.nents].str = tr;
        cat.ents[cat.nents].fmt = FMT_UNKNOWN;
        h = fnv1a(id) & cat.mask;
        while (cat.slots[h])
            h = (h + 1) & cat.mask;
        cat.slots[h] = ++cat.nents;
    }
    cat.n_loaded = (long) cat.nents;
    cat.state = 1;
    return (int) cat.nents;
}

static int
lang_ok(const char *l)
{
    int k = 0;

    if (!l || !*l)
        return 0;
    for (; l[k]; k++) {
        char c = l[k];

        if (k >= (int) sizeof cat.lang - 1)
            return 0;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'
              || c == '-'))
            return 0;
    }
    return strcmp(l, "en") && strcmp(l, "C") && strncmp(l, "en_", 3);
}

static void
autoload(void)
{
    const char *lang = nhl_getenv("NETHACK_LANG"), *path;
    char fname[64];
#ifndef NHL10N_STANDALONE
    int late = iflags.window_inited ? 1 : 0;
#else
    int late = 1;
#endif

#ifdef NH_L10N_DEFAULT_LANG
    if (!lang)
        lang = NH_L10N_DEFAULT_LANG;
#endif
    if (!lang_ok(lang)) {
        cat.state = -1;
        return;
    }
    (void) strncpy(cat.lang, lang, sizeof cat.lang - 1);
    cat.lang[sizeof cat.lang - 1] = '\0';
    path = nhl_getenv("NETHACK_L10N_CATALOG");
    if (!path || !*path) {
        (void) snprintf(fname, sizeof fname, "nhl10n-%s.mo", cat.lang);
#ifndef NHL10N_STANDALONE
        path = fqname(fname, DATAPREFIX, 0);
#else
        path = fname;
#endif
    }
    if (nhl10n_load_file(path) >= 0) {
        cat.state = 1;
    } else if (late || cat.tried_early) {
        cat.state = -1;     /* give up for this session */
    } else {
        /* very early message (before the window port is up, and possibly
           before the data directory is known): try once more later */
        cat.tried_early = 1;
        cat.state = 0;
    }
}

static const struct nhl_entry *
find(const char *key)
{
    nhl_u32 h;

    if (cat.state == 0) {
#ifndef NHL10N_STANDALONE
        if (cat.tried_early && !iflags.window_inited)
            return 0;
#endif
        autoload();
    }
    if (cat.state != 1 || !key || !*key || !cat.nents)
        return 0;
    h = fnv1a(key) & cat.mask;
    while (cat.slots[h]) {
        const struct nhl_entry *e = &cat.ents[cat.slots[h] - 1];

        if (!strcmp(e->id, key))
            return e;
        h = (h + 1) & cat.mask;
    }
    return 0;
}

/* NetHack-FA debugging: with $NETHACK_L10N_MISSLOG set, every lookup of
   English text that has no translation is appended to that file, so play
   sessions show exactly which visible strings are still untranslated */
static void
misslog(const char *kind, const char *s)
{
    static int state = 0; /* 0 unknown, 1 on, -1 off */
    static FILE *fp = 0;
    const char *p;
    int letters = 0;

    if (state < 0 || cat.state != 1 || !s)
        return;
    if (!state) {
        const char *path = nhl_getenv("NETHACK_L10N_MISSLOG");

        fp = (path && *path) ? fopen(path, "a") : 0;
        state = fp ? 1 : -1;
        if (state < 0)
            return;
    }
    for (p = s; *p && letters < 2; p++)
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z'))
            letters++;
        else
            letters = 0;
    if (letters < 2)
        return;
    /* text already in Arabic script was translated earlier (a window
       port looking it up again); only English text is a miss */
    for (p = s; *p; p++)
        if ((unsigned char) *p >= 0xD8 && (unsigned char) *p <= 0xDB)
            return;
    fprintf(fp, "%s\t", kind);
    for (p = s; *p; p++)
        if (*p == '\n')
            fputs("\\n", fp);
        else if (*p == '\t')
            fputs("\\t", fp);
        else
            fputc(*p, fp);
    fputc('\n', fp);
    fflush(fp);
}

void
nhl10n_misslog(const char *kind, const char *s)
{
    misslog(kind, s);
}

/*
 * NetHack-FA: text composed with Sprintf()/Strcat() before it is shown
 * ("What do you want to call <mon>?", "To contact local support, ...")
 * never meets its format in the catalog, although the extractor put the
 * format there.  When a whole-text lookup misses, the text is matched
 * against the catalog's formats: every literal piece must match exactly,
 * %s takes any text, %d/%ld/%u digits, %c one character.  Only formats
 * with plain conversions, a literal between any two conversions and at
 * least six letters of their own take part.  A match is filled into the
 * translation with English string pieces translated when they have an
 * entry of their own.
 */

static int
fm_plain(const char *f, int *letters)
{
    int conv = 0, prevconv = 0;

    *letters = 0;
    for (; *f; f++) {
        if (*f == '%') {
            f++;
            if (*f == '%') {
                prevconv = 0;
                continue;
            }
            if (*f == 'l')
                f++;
            if (!*f || !strchr("sduc", *f))
                return -1;
            if (prevconv)
                return -1; /* two conversions in a row: ambiguous */
            prevconv = 1, conv++;
            continue;
        }
        if ((unsigned char) *f >= 0x80 || *f == '\004' || *f == '\n')
            return -1;
        if ((*f >= 'a' && *f <= 'z') || (*f >= 'A' && *f <= 'Z'))
            (*letters)++;
        prevconv = 0;
    }
    return conv;
}

static unsigned
fm_key(const char *s, size_t n)
{
    unsigned h = 5381;
    size_t i;

    for (i = 0; i < n && s[i]; i++)
        h = h * 33 + (unsigned char) s[i];
    return h & (NHL_FMT_BUCKETS - 1);
}

static void
fm_build(void)
{
    nhl_u32 i;

    fm_built = 1;
    if (!cat.nents)
        return;
    fm_head = (nhl_u32 *) nhl_alloc(2UL * NHL_FMT_BUCKETS * sizeof (nhl_u32));
    fm_next = (nhl_u32 *) nhl_alloc((unsigned long) cat.nents * sizeof (nhl_u32));
    if (!fm_head || !fm_next)
        return;
    (void) memset(fm_head, 0, 2UL * NHL_FMT_BUCKETS * sizeof (nhl_u32));
    for (i = 0; i < cat.nents; i++) {
        const char *id = cat.ents[i].id;
        int letters, nconv;
        unsigned b;
        size_t n;

        fm_next[i] = 0;
        if (!strchr(id, '%'))
            continue;
        nconv = fm_plain(id, &letters);
        if (nconv < 1 || letters < 6 || strlen(id) < 8)
            continue;
        n = strlen(id);
        if (id[0] != '%') {
            if (strlen(id) < 3 || id[1] == '%' || id[2] == '%')
                continue;
            b = fm_key(id, 3);
        } else {
            /* starts with a conversion: keyed by its last character,
               which must be literal */
            if (id[n - 2] == '%' || (n > 2 && id[n - 3] == '%'
                                     && id[n - 2] == 'l'))
                continue;
            b = NHL_FMT_BUCKETS + fm_key(id + n - 1, 1);
        }
        fm_next[i] = fm_head[b];
        fm_head[b] = i + 1;
    }
}

struct fm_cap {
    const char *p;
    size_t len;
    char conv;
    char plural; /* %s right after a letter: "point%s" */
};

/* match text s against format f; caps filled in order */
static int
fm_match(const char *f0, const char *f, const char *s, struct fm_cap *caps,
         int ncap)
{
    const char *pf = 0; /* f at '%', when a literal came just before */

    while (*f && *f != '%') {
        if (*f++ != *s++)
            return 0;
    }
    if (!*f)
        return !*s;
    /* f at '%' */
    if (f > f0)
        pf = f;
    if (f[1] == '%') {
        if (*s != '%')
            return 0;
        return fm_match(f0, f + 2, s + 1, caps, ncap);
    }
    {
        const char *g = f + 1, *lit, *t;
        char conv;
        size_t litlen = 0;

        if (*g == 'l')
            g++;
        conv = *g++;
        if (ncap >= NHL_MAX_ARGS)
            return 0;
        caps[ncap].plural = (conv == 's' && pf
                             && ((pf[-1] >= 'a' && pf[-1] <= 'z')
                                 || (pf[-1] >= 'A' && pf[-1] <= 'Z')));
        lit = g;
        while (lit[litlen] && lit[litlen] != '%')
            litlen++;
        if (conv == 'c') {
            if (!*s)
                return 0;
            caps[ncap].p = s, caps[ncap].len = 1, caps[ncap].conv = 'c';
            return fm_match(f0, g, s + 1, caps, ncap + 1);
        }
        for (t = s; ; t++) {
            if (conv == 'd' || conv == 'u') {
                const char *q = s;

                if (q < t && *q == '-')
                    q++;
                if (t == s)
                    goto next;
                for (; q < t; q++)
                    if (*q < '0' || *q > '9')
                        return 0;
            }
            if (!litlen ? !*t : !strncmp(t, lit, litlen)) {
                caps[ncap].p = s, caps[ncap].len = (size_t) (t - s);
                caps[ncap].conv = conv;
                if (fm_match(f0, g, t, caps, ncap + 1))
                    return 1;
            }
 next:
            if (!*t)
                break;
        }
        return 0;
    }
}

static int
fm_ncaps(const char *f)
{
    int n = 0;

    for (; *f; f++)
        if (*f == '%') {
            if (f[1] == '%') {
                f++;
                continue;
            }
            n++;
        }
    return n;
}

/* translation of an English piece of composed text: the piece itself,
   or the piece without a leading article (Persian has none) */
static const char *
fm_piece_tr(const char *piece)
{
    const char *tr;

    if (!nhl_ascii_word(piece))
        return 0;
    if ((tr = nhl10n_lookup(piece)) != 0 && *tr)
        return tr;
    if (!strncmp(piece, "a ", 2))
        tr = nhl10n_lookup(piece + 2);
    else if (!strncmp(piece, "an ", 3))
        tr = nhl10n_lookup(piece + 3);
    else if (!strncmp(piece, "the ", 4))
        tr = nhl10n_lookup(piece + 4);
    else if (!strncmp(piece, "The ", 4))
        tr = nhl10n_lookup(piece + 4);
    return (tr && *tr) ? tr : 0;
}

/* an English word (all lower case, three letters or more) */
static int
fm_has_english_word(const char *s)
{
    int run = 0, upper = 0;

    for (;; s++) {
        if (*s >= 'a' && *s <= 'z') {
            run++;
        } else if (*s >= 'A' && *s <= 'Z') {
            run++, upper = 1;
        } else {
            if (run >= 3 && !upper)
                return 1;
            run = 0, upper = 0;
            if (!*s)
                return 0;
        }
    }
}

static const char *
fm_fill(const struct nhl_entry *e, struct fm_cap *caps, int n)
{
    static char ring[4][NHL_FMBUF * 2];
    static int ri = 0;
    char *out = ring[ri = (ri + 1) & 3], piece[NHL_FMBUF];
    const char *t = e->str;
    size_t o = 0, sz = sizeof ring[0];
    int next = 0, lit_letters = 0, eng_letters = 0, i;

    /* English left in the pieces must not outweigh the format's own
       words, or the result is a half-translated jumble */
    (void) fm_plain(e->id, &lit_letters);
    for (i = 0; i < n; i++) {
        size_t l = caps[i].len < sizeof piece - 1 ? caps[i].len
                                                   : sizeof piece - 1;
        const char *q;

        if (caps[i].conv != 's' || caps[i].plural)
            continue;
        (void) memcpy(piece, caps[i].p, l);
        piece[l] = '\0';
        if (fm_piece_tr(piece))
            continue;
        if (fm_has_english_word(piece))
            return 0; /* would leave an English word in the sentence */
        for (q = piece; *q; q++)
            if ((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z'))
                eng_letters++;
    }
    if (eng_letters > lit_letters)
        return 0;

    while (*t && o + 1 < sz) {
        int a = -1;

        if (*t != '%') {
            out[o++] = *t++;
            continue;
        }
        t++;
        if (*t == '%') {
            out[o++] = '%', t++;
            continue;
        }
        if (*t >= '1' && *t <= '9' && t[1] == '$')
            a = *t - '1', t += 2;
        else
            a = next++;
        if (*t == 'l')
            t++;
        if (*t)
            t++;
        if (a < 0 || a >= n)
            return 0;
        {
            size_t l = caps[a].len < sizeof piece - 1 ? caps[a].len
                                                       : sizeof piece - 1;
            const char *src = piece, *tr;

            (void) memcpy(piece, caps[a].p, l);
            piece[l] = '\0';
            if (caps[a].plural && (!strcmp(piece, "s")
                                   || !strcmp(piece, "es")))
                piece[0] = '\0'; /* English plural ending */
            else if (caps[a].conv == 's' && (tr = fm_piece_tr(piece)) != 0)
                src = tr;
            while (*src && o + 1 < sz)
                out[o++] = *src++;
        }
    }
    out[o] = '\0';
    nhl10n_utf8_trim_partial(out);
    return out;
}

static const char *
fm_lookup(const char *s)
{
    struct fm_cap caps[NHL_MAX_ARGS];
    int letters = 0, pass;
    const char *p;
    size_t n;

    if (cat.state != 1 || !s)
        return 0;
    for (p = s; *p; p++)
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z'))
            letters++;
    n = (size_t) (p - s);
    if (letters < 6 || n < 8 || n >= NHL_FMBUF)
        return 0;
    if (!fm_built)
        fm_build();
    if (!fm_head)
        return 0;
    for (pass = 0; pass < 2; pass++) {
        nhl_u32 k = pass ? fm_head[NHL_FMT_BUCKETS + fm_key(s + n - 1, 1)]
                         : fm_head[fm_key(s, 3)];

        for (; k; k = fm_next[k - 1]) {
            struct nhl_entry *e = &cat.ents[k - 1];
            int nc;

            if (pass == 0 && e->id[0] == '%')
                continue;
            if (e->fmt == FMT_UNKNOWN)
                e->fmt = nhl10n_formats_compatible(e->id, e->str) ? FMT_OK
                                                                  : FMT_BAD;
            if (e->fmt != FMT_OK)
                continue;
            nc = fm_ncaps(e->id);
            if (fm_match(e->id, e->id, s, caps, 0)) {
                const char *r = fm_fill(e, caps, nc);

                if (r)
                    return r;
            }
        }
    }
    return 0;
}

const char *
nhl10n_gettext(const char *msgid)
{
    const struct nhl_entry *e = find(msgid);

    if (!e) {
        const char *m = fm_lookup(msgid);

        if (m)
            return m;
        misslog("text", msgid);
    }
    return e ? e->str : msgid;
}

/* the translation of msgid if it fits in siz bytes, else msgid */
const char *
nhl10n_gettext_fit(const char *msgid, size_t siz)
{
    const char *tr = nhl10n_gettext(msgid);

    return (tr == msgid || strlen(tr) < siz) ? tr : msgid;
}

/* snprintf() with the format looked up in the catalog (NHL_SNPRINTF);
   a translation that does not fit buf is dropped for the English, so a
   buffer never holds half a sentence.  Adapted from i18n_snprintf_fit()
   of NetHack PR #1922 (g4b0) */
int
nhl10n_snprintf_fit(char *buf, size_t siz, const char *fmt, ...)
{
    va_list ap;
    const char *tr = nhl10n_fmt(fmt);
    int n = -1;

    if (!buf || !siz)
        return -1;
    if (tr != fmt) {
        char tbuf[1024];

        va_start(ap, fmt);
        n = nhl10n_vformat_tr(tbuf, sizeof tbuf, fmt, tr, ap);
        va_end(ap);
        if (n >= 0 && (size_t) n + 1 < sizeof tbuf && (size_t) n < siz) {
            (void) memcpy(buf, tbuf, (size_t) n + 1);
            return n;
        }
    }
    va_start(ap, fmt);
    n = vsnprintf(buf, siz, fmt, ap);
    va_end(ap);
    return n;
}

/* exact entry, else a whole-sentence format that the composed English
   text s matches (as nhl10n_gettext() does); NULL, and no miss-log line,
   when neither translates it.  For lines built outside pline(), such as
   the ^X attribute lines (approach adapted from NetHack PR #1922) */
const char *
nhl10n_lookup_fm(const char *s)
{
    const struct nhl_entry *e = s ? find(s) : 0;

    if (e)
        return e->str;
    return s ? fm_lookup(s) : (const char *) 0;
}

/* like nhl10n_gettext() but NULL, and no miss-log line, when the
   catalog has no translation (for callers with further fallbacks) */
const char *
nhl10n_lookup(const char *msgid)
{
    const struct nhl_entry *e = msgid ? find(msgid) : 0;

    return e ? e->str : (const char *) 0;
}

const char *
nhl10n_pgettext(const char *ctx, const char *msgid)
{
    char kbuf[512];
    size_t lc, lm;
    const struct nhl_entry *e;

    if (!ctx || !msgid)
        return msgid;
    lc = strlen(ctx), lm = strlen(msgid);
    if (lc + 1 + lm + 1 > sizeof kbuf)
        return msgid;
    (void) memcpy(kbuf, ctx, lc);
    kbuf[lc] = '\004';
    (void) memcpy(kbuf + lc + 1, msgid, lm + 1);
    e = find(kbuf);
    return e ? e->str : msgid;
}

/* like nhl10n_pgettext() but returns NULL when the catalog has no
   translation (used by the noun-phrase grammar to choose fallbacks) */
const char *
nhl10n_pgettext_opt(const char *ctx, const char *msgid)
{
    const char *t = ctx ? nhl10n_pgettext(ctx, msgid)
                        : nhl10n_gettext(msgid);

    return (t == msgid) ? (const char *) 0 : t;
}

/* Persian (Extended Arabic-Indic) digits for n; returns buf */
char *
nhl10n_fa_number(char *buf, size_t bufsz, long n)
{
    char tmp[32], *p;
    size_t k = 0;

    if (!buf || bufsz < 2)
        return buf;
    (void) snprintf(tmp, sizeof tmp, "%ld", n);
    for (p = tmp; *p && k + 3 < bufsz; p++) {
        if (*p >= '0' && *p <= '9') {
            /* U+06F0..U+06F9 = DB B0..DB B9 */
            buf[k++] = (char) 0xDB;
            buf[k++] = (char) (0xB0 + (*p - '0'));
        } else {
            buf[k++] = *p;
        }
    }
    buf[k] = '\0';
    return buf;
}

/* NetHack-FA: a format with no words of its own ("%s %s", "%s %s!",
   "%s, %s.") needs no translation, but its English string arguments
   ("whickers.", "yelps") still do; pline() uses it as its own
   translation when the whole sentence is not in the catalog */
int
nhl10n_fmt_bare(const char *fmt)
{
    const char *f = fmt;
    int convs = 0;

    if (!f || !strchr(f, '%'))
        return 0;
    while (*f) {
        if (*f == '%') {
            f++;
            if (*f == '%') {
                f++;
                continue;
            }
            while (*f && !strchr("diouxXceEfFgGaAsp", *f)) {
                if ((*f >= 'a' && *f <= 'z') || (*f >= 'A' && *f <= 'Z')) {
                    if (!strchr("hlLzjt", *f))
                        return 0;
                }
                f++;
            }
            if (!*f)
                return 0;
            if (*f == 's')
                convs++;
            f++;
            continue;
        }
        if ((*f >= 'a' && *f <= 'z') || (*f >= 'A' && *f <= 'Z')
            || (unsigned char) *f >= 0x80)
            return 0;
        f++;
    }
    return convs > 0;
}

/* translation of a printf format, used only if argument-compatible */
const char *
nhl10n_fmt(const char *fmt)
{
    struct nhl_entry *e = (struct nhl_entry *) find(fmt);

    if (!e) {
        misslog("fmt", fmt);
        return fmt;
    }
    if (e->fmt == FMT_UNKNOWN) {
        e->fmt = nhl10n_formats_compatible(fmt, e->str) ? FMT_OK : FMT_BAD;
        if (e->fmt == FMT_BAD)
            cat.n_bad_fmt++;
    }
    return (e->fmt == FMT_OK) ? e->str : fmt;
}

/*
 * Messages with numbers in them: "Your strength is 18/03." is looked up
 * as "Your strength is %d/%d." and the numbers, as written in the
 * English text, are put back into the translation (positional %N$d
 * allowed).  Returns out, or NULL when the text has no numbers or the
 * template has no usable translation.
 */
#define NHL_MAXNUM 8
const char *
nhl10n_numtr(const char *s, char *out, size_t outsz)
{
    char key[512], nums[NHL_MAXNUM][24];
    const char *p, *t;
    struct nhl_entry *e;
    size_t k = 0, o = 0;
    int n = 0, next = 0;

    if (!s || !out || outsz < 2)
        return (const char *) 0;
    for (p = s; *p; ) {
        if (k + 4 >= sizeof key)
            return (const char *) 0;
        if (*p >= '0' && *p <= '9') {
            size_t l = 0;

            if (n >= NHL_MAXNUM)
                return (const char *) 0;
            while (p[l] >= '0' && p[l] <= '9' && l < sizeof nums[0] - 1)
                l++;
            if (p[l] >= '0' && p[l] <= '9')
                return (const char *) 0;
            (void) memcpy(nums[n], p, l);
            nums[n++][l] = '\0';
            key[k++] = '%', key[k++] = 'd';
            p += l;
        } else if (*p == '%') {
            key[k++] = '%', key[k++] = '%';
            p++;
        } else {
            key[k++] = *p++;
        }
    }
    key[k] = '\0';
    if (!n || !(e = (struct nhl_entry *) find(key)))
        return (const char *) 0;
    if (!nhl10n_formats_compatible(key, e->str))
        return (const char *) 0;
    for (t = e->str; *t && o + 1 < outsz; ) {
        const char *num = 0;

        if (t[0] == '%' && t[1] == '%') {
            out[o++] = '%';
            t += 2;
            continue;
        }
        if (t[0] == '%' && t[1] == 'd') {
            num = (next < n) ? nums[next++] : "";
            t += 2;
        } else if (t[0] == '%' && t[1] >= '1' && t[1] <= '9' && t[2] == '$'
                   && t[3] == 'd') {
            int i = t[1] - '1';

            num = (i < n) ? nums[i] : "";
            t += 4;
        }
        if (num) {
            while (*num && o + 1 < outsz)
                out[o++] = *num++;
            continue;
        }
        out[o++] = *t++;
    }
    out[o] = '\0';
    (void) nhl10n_utf8_trim_partial(out);
    return out;
}

const char *
nhl10n_lang(void)
{
    if (cat.state == 0)
        (void) find("");
    return (cat.state == 1) ? cat.lang : "en";
}

void
nhl10n_stats(long *loaded, long *rejected_utf8, long *rejected_format)
{
    if (loaded)
        *loaded = cat.n_loaded;
    if (rejected_utf8)
        *rejected_utf8 = cat.n_bad_utf8;
    if (rejected_format)
        *rejected_format = cat.n_bad_fmt;
}


/*
 * ---- helpers for UTF-8 text and right-to-left user interfaces ----
 *
 * The engine keeps all text as byte strings.  With a translation loaded
 * these bytes are UTF-8, so any code that cuts a string at a byte count
 * must move the cut to a code point boundary, and Latin technical tokens
 * (keys, commands, file names, coordinates) that are embedded in
 * right-to-left text must be wrapped in Unicode directional isolates so
 * the bidi algorithm does not reorder them with the surrounding text.
 * These helpers never reverse or reorder text themselves.
 */

#define NHL_IS_CONT(c) ((((unsigned char) (c)) & 0xC0) == 0x80)

/* largest code point boundary <= n in s (s has at least n bytes) */
size_t
nhl10n_utf8_floor(const char *s, size_t n)
{
    size_t i = n, back = 0;

    if (!s)
        return 0;
    while (i > 0 && back < 3 && NHL_IS_CONT(s[i])) {
        i--, back++;
    }
    /* s[i] is a lead byte (or 4+ continuation bytes: invalid data, keep) */
    if (i > 0 && NHL_IS_CONT(s[i]))
        return n;
    return i;
}

/* truncate s in place to at most maxbytes bytes without splitting a
   UTF-8 sequence; returns the new length */
size_t
nhl10n_utf8_truncate(char *s, size_t maxbytes)
{
    size_t len, cut;

    if (!s)
        return 0;
    len = strlen(s);
    if (len <= maxbytes)
        return len;
    cut = nhl10n_utf8_floor(s, maxbytes);
    s[cut] = '\0';
    return cut;
}

/* remove an incomplete UTF-8 sequence from the end of s (left behind by a
   byte-counting strncat/strncpy); returns the new length */
size_t
nhl10n_utf8_trim_partial(char *s)
{
    size_t len, i, need;
    unsigned char c;

    if (!s)
        return 0;
    len = strlen(s);
    i = len;
    while (i > 0 && len - i < 4 && NHL_IS_CONT(s[i - 1]))
        i--;
    if (i == 0)
        return len;
    c = (unsigned char) s[i - 1];
    need = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
    if (c >= 0xC0 && (len - (i - 1)) < need) {
        s[i - 1] = '\0';
        return i - 1;
    }
    return len;
}

/* Shorten src (srclen bytes, srclen >= dstsz) into dst (dstsz bytes incl.
   NUL) as "head...tail", keeping about tailbytes bytes of the end; both
   cuts are on code point boundaries.  dst may be the same as src. */
void
nhl10n_utf8_ellipsize(char *dst, size_t dstsz, const char *src,
                      size_t srclen, size_t tailbytes)
{
    size_t t, tl, h, limit;

    if (!dst || dstsz < 8 || !src)
        return;
    if (srclen < dstsz) {
        if (dst != src)
            (void) memmove(dst, src, srclen);
        dst[srclen] = '\0';
        return;
    }
    if (tailbytes > dstsz / 2)
        tailbytes = dstsz / 2;
    t = srclen - tailbytes;
    while (t < srclen && NHL_IS_CONT(src[t]))
        t++;
    tl = srclen - t;
    limit = dstsz - 1 - 3 - tl;
    h = nhl10n_utf8_floor(src, limit);
    (void) memmove(dst + h + 3, src + t, tl); /* tail first: t > h + 3 */
    if (dst != src)
        (void) memmove(dst, src, h);
    dst[h] = dst[h + 1] = dst[h + 2] = '.';
    dst[h + 3 + tl] = '\0';
}

/* override the language tag reported by nhl10n_lang() (unit tests, and
   ports that load a catalog themselves with nhl10n_load_file()) */
void
nhl10n_set_lang(const char *lang)
{
    if (!lang_ok(lang))
        return;
    (void) strncpy(cat.lang, lang, sizeof cat.lang - 1);
    cat.lang[sizeof cat.lang - 1] = '\0';
}

/* languages written right to left */
int
nhl10n_lang_is_rtl(const char *lang)
{
    static const char *const rtl[] = { "fa", "ar", "he", "ur", "ps",
                                       "ckb", "yi", "dv", "sd", 0 };
    int i;
    size_t n;

    if (!lang)
        return 0;
    for (i = 0; rtl[i]; i++) {
        n = strlen(rtl[i]);
        if (!strncmp(lang, rtl[i], n)
            && (lang[n] == '\0' || lang[n] == '_' || lang[n] == '-'))
            return 1;
    }
    return 0;
}

/* is the active (loaded) user interface language right-to-left? */
int
nhl10n_rtl(void)
{
    return nhl10n_lang_is_rtl(nhl10n_lang());
}

/* Copy s into buf wrapped in a directional isolate when the interface
   is right-to-left: kind NHL_ISO_LTR uses LRI (U+2066) for tokens that
   are always left-to-right (keys, commands, paths, coordinates, numbers
   with units), NHL_ISO_AUTO uses FSI (U+2068) for text of unknown
   direction (player-supplied names).  Both end with PDI (U+2069).  In a
   left-to-right interface s is copied unchanged.  Never truncates in the
   middle of a code point; returns buf. */
char *
nhl10n_isolate(char *buf, size_t bufsz, const char *s, int kind)
{
    static const char lri[] = "\xE2\x81\xA6", fsi[] = "\xE2\x81\xA8",
                      pdi[] = "\xE2\x81\xA9";
    size_t n, room;

    if (!buf || !bufsz)
        return buf;
    buf[0] = '\0';
    if (!s)
        return buf;
    if (!nhl10n_rtl() || bufsz < 7 + 1) {
        (void) strncpy(buf, s, bufsz - 1);
        buf[bufsz - 1] = '\0';
        (void) nhl10n_utf8_trim_partial(buf);
        return buf;
    }
    room = bufsz - 1 - 6;
    n = strlen(s);
    if (n > room)
        n = nhl10n_utf8_floor(s, room);
    (void) memcpy(buf, (kind == NHL_ISO_AUTO) ? fsi : lri, 3);
    (void) memcpy(buf + 3, s, n);
    (void) memcpy(buf + 3 + n, pdi, 3);
    buf[3 + n + 3] = '\0';
    return buf;
}

#ifndef NHL10N_STANDALONE
/*
 * Data files.
 *
 * Help-style files are shown whole by the window port; a translated copy
 * "<name>-<lang>" (written at build time by tools/l10n/localize_data.py)
 * is opened instead when it exists.  Files the core reads a line or a
 * block at a time (rumors, engravings, epitaphs, oracles, data.base,
 * tribute) are translated here at run time, keyed by the same units
 * tools/l10n/extract.py puts in the catalog.
 */
void
nhl10n_display_file(const char *fname, boolean complain)
{
    char lname[BUFSZ];
    dlb *f;

    if (fname && (find(""), cat.state == 1) && cat.lang[0]
        && strlen(fname) + strlen(cat.lang) + 2 < sizeof lname) {
        Sprintf(lname, "%s-%s", fname, cat.lang);
        if ((f = dlb_fopen(lname, "r")) != 0) {
            (void) dlb_fclose(f);
            (*windowprocs.win_display_file)(lname, complain);
            return;
        }
    }
    (*windowprocs.win_display_file)(fname, complain);
}

/* one line read from a data file, translated in place when possible */
char *
nhl10n_data_line(char *buf, size_t bufsz)
{
    static const char cookie[] = "[cookie] ";
    const char *t;

    if (!buf || !*buf)
        return buf;
    t = nhl10n_gettext(buf);
    if (t == buf) {
        /* the catalog may hold the rumor without its fortune-cookie tag */
        if (!strncmp(buf, cookie, sizeof cookie - 1)
            && (t = nhl10n_gettext(buf + sizeof cookie - 1))
                   != buf + sizeof cookie - 1) {
            char tmp[BUFSZ];

            Snprintf(tmp, sizeof tmp, "%s%s", cookie, t);
            t = tmp;
            (void) strncpy(buf, t, bufsz - 1);
            buf[bufsz - 1] = '\0';
            (void) nhl10n_utf8_trim_partial(buf);
        }
        return buf;
    }
    (void) strncpy(buf, t, bufsz - 1);
    buf[bufsz - 1] = '\0';
    (void) nhl10n_utf8_trim_partial(buf);
    return buf;
}

/* multi-line units: collect the English lines, then show the translation
   of the whole block, or the English lines when there is none */
static char nhl_blk[16384];
static size_t nhl_blen;
static boolean nhl_blk_over;

void
nhl10n_blk_reset(void)
{
    nhl_blk[0] = '\0';
    nhl_blen = 0;
    nhl_blk_over = FALSE;
}

void
nhl10n_blk_add(const char *line)
{
    size_t l = strlen(line);

    if (nhl_blk_over || nhl_blen + l + 2 >= sizeof nhl_blk) {
        nhl_blk_over = TRUE;
        return;
    }
    if (nhl_blen)
        nhl_blk[nhl_blen++] = '\n';
    (void) memcpy(nhl_blk + nhl_blen, line, l + 1);
    nhl_blen += l;
}

/* put the block into win; 'trim' drops leading and trailing empty lines
   from the lookup key (the tribute passages are extracted that way);
   'tabs' expands tabs on output (data.base); returns the last non-empty
   line shown, in a static buffer */
const char *
nhl10n_blk_put(winid win, const char *ctx, boolean trim, boolean tabs)
{
    static char last[BUFSZ];
    char line[BUFSZ + 8];
    const char *key = nhl_blk, *t, *p, *q;
    char *e;

    last[0] = '\0';
    if (nhl_blk_over) /* too long to look up: English, unchanged */
        key = 0;
    if (key && trim) {
        while (*key == '\n')
            key++;
        e = nhl_blk + nhl_blen;
        while (e > key && e[-1] == '\n')
            *--e = '\0';
    }
    t = !key ? 0 : ctx ? nhl10n_pgettext(ctx, key) : nhl10n_gettext(key);
    if (!t || t == key) /* untranslated: the English lines as they were */
        t = nhl_blk;
    for (p = t; ; p = q + 1) {
        size_t n;

        q = strchr(p, '\n');
        n = q ? (size_t) (q - p) : strlen(p);
        if (n > BUFSZ - 1)
            n = nhl10n_utf8_floor(p, BUFSZ - 1);
        (void) memcpy(line, p, n);
        line[n] = '\0';
        if (tabs && strchr(line, '\t'))
            (void) tabexpand(line);
        (*windowprocs.win_putstr)(win, 0, line);
        if (*line)
            Strcpy(last, line);
        if (!q)
            break;
    }
    nhl10n_blk_reset();
    return last;
}
#endif /* !NHL10N_STANDALONE */

#else /* !NH_L10N */

/* ISO C forbids an empty translation unit */
typedef int nhl10n_unused_t;

#endif /* NH_L10N */

/*nhl10n.c*/
