/* NetHack-FA 5.0.0	nhl10n.h	message catalog (localization) layer */
/* Copyright (c) NetHack-FA contributors, 2026.                         */
/* NetHack may be freely redistributed.  See license for details.       */

#ifndef NHL10N_H
#define NHL10N_H

/*
 * Gettext-style message catalog lookup for NetHack-FA.
 *
 * The layer is compiled in only when NH_L10N is defined.  Without it every
 * macro below is the identity and no code is generated, so an untranslated
 * build is byte-for-byte the upstream message path.
 *
 * With NH_L10N defined, a catalog is loaded lazily on first lookup:
 *   - language:  $NETHACK_LANG, else NH_L10N_DEFAULT_LANG if defined;
 *                "en", "C" or empty disables translation;
 *   - catalog:   $NETHACK_L10N_CATALOG if set (full path), else the file
 *                "nhl10n-<lang>.mo" looked up in the data directory.
 * The catalog is a standard GNU .mo file (msgfmt, or tools/l10n/compile.py).
 *
 * msgid conventions: the msgid is the original English string; for printf
 * style messages it is the complete format string as vpline() receives it
 * (so You("feel %s.") is looked up as "You feel %s.").  Context-qualified
 * entries use the gettext convention "context\004msgid".
 *
 * Safety: catalog strings that are not valid UTF-8 are ignored at load
 * time, and a translation used as a printf format (nhl10n_fmt) is used only
 * if its conversion specifications consume exactly the same argument types
 * as the original; otherwise the English format is used.  A bad
 * translation therefore can never crash vsnprintf().
 */

#ifdef NH_L10N

#include <stdarg.h>
#include <stddef.h>

extern const char *nhl10n_gettext(const char *msgid);
extern const char *nhl10n_pgettext(const char *ctx, const char *msgid);
extern const char *nhl10n_fmt(const char *fmt);
extern int nhl10n_fmt_bare(const char *fmt);
extern void nhl10n_misslog(const char *kind, const char *s);
extern const char *nhl10n_lookup(const char *msgid);
extern const char *nhl10n_lookup_fm(const char *s);
extern const char *nhl10n_gettext_fit(const char *msgid, size_t siz);
extern int nhl10n_snprintf_fit(char *buf, size_t siz, const char *fmt, ...);
extern const char *nhl10n_numtr(const char *s, char *out, size_t outsz);
#ifndef NHL10N_STANDALONE
extern void nhl10n_display_file(const char *fname, boolean complain);
extern char *nhl10n_data_line(char *buf, size_t bufsz);
extern void nhl10n_blk_reset(void);
extern void nhl10n_blk_add(const char *line);
extern const char *nhl10n_blk_put(winid win, const char *ctx, boolean trim,
                                  boolean tabs);
#endif
extern const char *nhl10n_pgettext_opt(const char *ctx, const char *msgid);
extern char *nhl10n_fa_number(char *buf, size_t bufsz, long n);
extern int nhl10n_load_file(const char *path);
extern void nhl10n_unload(void);
extern const char *nhl10n_lang(void);
extern void nhl10n_stats(long *loaded, long *rejected_utf8,
                         long *rejected_format);
extern int nhl10n_formats_compatible(const char *orig, const char *trans);
extern int nhl10n_utf8_valid(const char *s, unsigned long len);
extern const char *nhl10n_lookup_tmpl(const char *s, char *buf,
                                      size_t bufsz);
extern int nhl10n_vformat_tr(char *out, size_t outsz, const char *orig,
                             const char *trans, va_list ap);

/* UTF-8 / right-to-left helpers (see nhl10n.c) */
#define NHL_ISO_LTR 0  /* LRI ... PDI: keys, commands, paths, coords */
#define NHL_ISO_AUTO 1 /* FSI ... PDI: text of unknown direction */
extern size_t nhl10n_utf8_floor(const char *s, size_t n);
extern size_t nhl10n_utf8_truncate(char *s, size_t maxbytes);
extern size_t nhl10n_utf8_trim_partial(char *s);
extern void nhl10n_utf8_ellipsize(char *dst, size_t dstsz, const char *src,
                                  size_t srclen, size_t tailbytes);
extern int nhl10n_lang_is_rtl(const char *lang);
extern int nhl10n_rtl(void);
extern void nhl10n_set_lang(const char *lang);
extern char *nhl10n_isolate(char *buf, size_t bufsz, const char *s,
                            int kind);

#define NHL_(s) nhl10n_gettext(s)
#define NHL_P(ctx, s) nhl10n_pgettext((ctx), (s))
#define NHL_FMT(s) nhl10n_fmt(s)
/* snprintf() of a whole translated format (falls back to the English) */
#define NHL_SNPRINTF nhl10n_snprintf_fit
#define NHL_FIT(s, siz) nhl10n_gettext_fit((s), (siz))

#else /* !NH_L10N */

#define NHL_(s) (s)
#define NHL_P(ctx, s) (s)
#define NHL_FMT(s) (s)
#define NHL_SNPRINTF Snprintf
#define NHL_FIT(s, siz) (s)

#endif /* NH_L10N */

/* marks a string for extraction without translating it at that point */
#define NHL_N(s) (s)

#endif /* NHL10N_H */
