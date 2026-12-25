/* NetHack-FA 5.0.0	winandroid.c	Android window port            */
/* Copyright (c) NetHack-FA contributors, 2026.                        */
/* NetHack may be freely redistributed.  See license for details.      */

/*
 * Window port for the Android app ("android" in windowtype).
 *
 * The game runs on its own thread; every window procedure below runs on
 * that thread.  Output (map, messages, status) is pushed to the UI through
 * winandroid.h; input calls block in the UI bridge until the player acts.
 *
 * Text model (same as the tty and Windows ports of NetHack-FA, see
 * documentation/RTL.md): strings stay UTF-8 and are never reversed or
 * reordered here.  Persian shaping and the Unicode bidi algorithm are
 * done by Android's text layout on the Kotlin side; the map is sent as
 * individual cells so it is always laid out left to right.  Fixed size
 * buffers are cut on code point boundaries with the nhl10n helpers.
 */

#include "hack.h"
#include "func_tab.h"
#include "dlb.h"
#include "winandroid.h"

#ifdef ANDROID_GRAPHICS

#ifndef NH_L10N
#error "the Android port of NetHack-FA is built with NH_L10N"
#endif
#include "nhl10n.h"
#include "nhl10n_fa.h"

#include <unistd.h>

#define NHA_MAXWIN 32
#define NHA_MSGHIST 200

struct nha_menuitem {
    anything id;
    int accel;
    int gaccel;
    int attr;
    int color;
    unsigned itemflags;
    uint32_t glyphcell;
    char *text;
};

struct nha_win {
    boolean used;
    int type;
    /* text lines (NHW_TEXT, or a NHW_MENU used as text) */
    char **lines;
    int nlines, maxlines;
    /* menu */
    boolean menu_started;
    struct nha_menuitem *items;
    int nitems, maxitems;
    char *prompt;
    unsigned long mbehavior;
};

static struct nha_win nwins[NHA_MAXWIN];

static uint32_t mapcells[ROWNO][COLNO];
static int map_curx = 0, map_cury = 0;
static boolean map_dirty = FALSE;

static char *msghist[NHA_MSGHIST];
static int msghist_n = 0, msghist_next = 0, msghist_iter = -1;
static int msgs_since_input = 0;

/* status */
static char stat_vals[MAXBLSTATS][MAXCO];
static const char *stat_fmt[MAXBLSTATS];
static boolean stat_active[MAXBLSTATS];
static long stat_cond = 0L;
static int stat_hp_pct = -1;
static long stat_hp = -1L, stat_hpmax = -1L;
static boolean stat_dirty = FALSE;

static boolean autosaving = FALSE; /* save requested by the app */
static boolean port_inited = FALSE;

static void nha_flush(void);
static void free_win(struct nha_win *);
void nha_note_player(void);
static boolean player_noted = FALSE;

/* ------------------------------------------------------------------ */
/* helpers */

static char *
nha_strdup(const char *s)
{
    return dupstr(s ? s : "");
}

static void
add_line(struct nha_win *w, const char *s)
{
    if (w->nlines >= w->maxlines) {
        int nmax = w->maxlines ? w->maxlines * 2 : 32;
        char **nl = (char **) alloc(nmax * sizeof(char *));

        if (w->lines) {
            memcpy(nl, w->lines, w->nlines * sizeof(char *));
            free(w->lines);
        }
        w->lines = nl;
        w->maxlines = nmax;
    }
    w->lines[w->nlines++] = nha_strdup(s);
}

static void
clear_lines(struct nha_win *w)
{
    int i;

    for (i = 0; i < w->nlines; i++)
        free(w->lines[i]);
    w->nlines = 0;
}

static void
clear_items(struct nha_win *w)
{
    int i;

    for (i = 0; i < w->nitems; i++)
        free(w->items[i].text);
    w->nitems = 0;
    if (w->prompt)
        free(w->prompt), w->prompt = 0;
}

static void
free_win(struct nha_win *w)
{
    clear_lines(w);
    clear_items(w);
    if (w->lines)
        free(w->lines);
    if (w->items)
        free(w->items);
    memset(w, 0, sizeof *w);
}

static struct nha_win *
getwin(winid id)
{
    if (id < 0 || id >= NHA_MAXWIN || !nwins[id].used)
        return (struct nha_win *) 0;
    return &nwins[id];
}

static uint32_t
glyph_cell(const glyph_info *gi)
{
    uint32_t cp, color, cell;

    if (!gi)
        return (uint32_t) ' ';
#ifdef ENHANCED_SYMBOLS
    if (gi->gm.u && gi->gm.u->utf32ch && SYMHANDLING(H_UTF8))
        cp = gi->gm.u->utf32ch;
    else
#endif
        cp = (uint32_t) (unsigned char) gi->ttychar;
    if (cp < 0x20 || cp == 0x7F)
        cp = ' ';
    else if (cp >= 0x80 && cp < 0x100)
        cp = '?'; /* 8-bit symbol sets are not used on Android */
    color = (uint32_t) gi->gm.sym.color;
    if (color >= CLR_MAX)
        color = NO_COLOR;
    cell = (cp & NHA_CELL_CP_MASK) | ((color & 0xF) << NHA_CELL_COLOR_SHIFT);
    if ((gi->gm.glyphflags & MG_PET) && iflags.hilite_pet)
        cell |= NHA_CELL_INVERSE;
    if ((gi->gm.glyphflags & MG_DETECT) && iflags.use_inverse)
        cell |= NHA_CELL_INVERSE;
    if ((gi->gm.glyphflags & MG_OBJPILE) && iflags.hilite_pile)
        cell |= NHA_CELL_UNDERLINE;
    if (gi->gm.glyphflags & MG_HERO)
        cell |= NHA_CELL_HERO;
    return cell;
}

static void
hist_add(const char *s)
{
    if (msghist[msghist_next])
        free(msghist[msghist_next]);
    msghist[msghist_next] = nha_strdup(s);
    msghist_next = (msghist_next + 1) % NHA_MSGHIST;
    if (msghist_n < NHA_MSGHIST)
        msghist_n++;
}

/* push status lines built from the fields collected by status_update */
static void
send_status(void)
{
    static const enum statusfields line1[] = {
        BL_TITLE, BL_STR, BL_DX, BL_CO, BL_IN, BL_WI, BL_CH, BL_ALIGN,
        BL_SCORE, BL_FLUSH
    };
    static const enum statusfields line2[] = {
        BL_LEVELDESC, BL_GOLD, BL_HP, BL_HPMAX, BL_ENE, BL_ENEMAX, BL_AC,
        BL_XP, BL_EXP, BL_HD, BL_TIME, BL_FLUSH
    };
    static const enum statusfields line3[] = {
        BL_HUNGER, BL_CAP, BL_CONDITION, BL_VERS, BL_WEAPON, BL_ARMOR,
        BL_TERRAIN, BL_FLUSH
    };
    const enum statusfields *order[3];
    char lines[3][BUFSZ * 2], buf[BUFSZ];
    const char *lp[3];
    int l, i;

    order[0] = line1, order[1] = line2, order[2] = line3;
    for (l = 0; l < 3; l++) {
        char *p = lines[l];

        *p = '\0';
        for (i = 0; order[l][i] != BL_FLUSH; i++) {
            enum statusfields f = order[l][i];

            if (!stat_active[f])
                continue;
            if (f == BL_CONDITION) {
                int c;

                for (c = 0; c < CONDITION_COUNT; c++) {
                    if ((stat_cond & conditions[c].mask) != 0L) {
                        const char *t = nhfa_status(conditions[c].text[0]);

                        if (strlen(p) + strlen(t) + 2 < sizeof lines[l])
                            Sprintf(eos(p), " %s", t);
                    }
                }
                continue;
            }
            if (!stat_vals[f][0])
                continue;
            if (f == BL_GOLD)
                (void) decode_mixed(buf, stat_vals[f]);
            else
                Strcpy(buf, stat_vals[f]);
            if (strlen(p) + strlen(buf) + 1 < sizeof lines[l])
                Strcat(p, buf);
        }
        (void) mungspaces(p);
        lp[l] = p;
    }
    nha_ui_status(lp, 3, stat_hp_pct);
    stat_dirty = FALSE;
}

static void
nha_flush(void)
{
    if (map_dirty) {
        nha_ui_map(&mapcells[0][0], COLNO, ROWNO, map_curx, map_cury);
        map_dirty = FALSE;
    }
    if (stat_dirty)
        send_status();
}

/* movement key of the current key set (number_pad, swap_yz) */
static int
nha_dirchar(int dx, int dy, boolean run)
{
    int dir;

    if (!dx && !dy)
        return (unsigned char) gc.Cmd.spkeys[NHKF_GETDIR_SELF];
    dir = xytodir(dx, dy);
    if (dir < 0 || dir >= N_DIRS)
        return '\033';
    if (!run)
        return (unsigned char) gc.Cmd.dirchars[dir];
    if (!gc.Cmd.num_pad)
        return (unsigned char) highc(gc.Cmd.dirchars[dir]);
    return (unsigned char) M(gc.Cmd.dirchars[dir]);
}

/* direction key from the hero towards map cell (cx,cy); sloppy taps
   snap to the nearest of the 8 directions like domouseaction() */
static int
nha_click_dir(int cx, int cy, boolean run)
{
    int dx = cx - u.ux, dy = cy - u.uy;

    if (dx > 2 * abs(dy))
        dx = 1, dy = 0;
    else if (dy > 2 * abs(dx))
        dx = 0, dy = 1;
    else if (dx < -2 * abs(dy))
        dx = -1, dy = 0;
    else if (dy < -2 * abs(dx))
        dx = 0, dy = -1;
    else
        dx = sgn(dx), dy = sgn(dy);
    return nha_dirchar(dx, dy, run);
}

/* a movement prefix (F, m, G, ...) waits for its direction */
static boolean
nha_prefix_pending(void)
{
    return (svc.context.forcefight || iflags.menu_requested
            || (gd.domove_attempting & (DOMOVE_RUSH | DOMOVE_WALK)) != 0L);
}

/* turn a direction-pad code or a map tap into what the core expects for
   the wait in 'mode'; -1: ignore it and wait again */
static int
nha_xlate(int r, int mode, coordxy *x, coordxy *y, int *mod)
{
    if (r >= NHA_KEY_DIR && r < NHA_KEY_DIR + 0x20) {
        int v = r - NHA_KEY_DIR;
        int dx = (v & 3) - 1, dy = ((v >> 2) & 3) - 1;

        if (dx < -1 || dx > 1 || dy < -1 || dy > 1)
            return -1;
        return nha_dirchar(dx, dy, (v & NHA_KEY_DIR_RUN) != 0);
    }
    if (r < 0) {
        int v = -r - 1;
        int cx = v & 0xFF, cy = (v >> 8) & 0xFF, cmod = (v >> 16) & 0xFF;

        if (!isok(cx, cy))
            return -1;
        if (mode & NHA_MODE_DIR)
            return nha_click_dir(cx, cy, (cmod & NHA_CLICK_RUN) != 0);
        if (NHA_MODE_BASE(mode) != NHA_MODE_POS || !x || !y || !mod)
            return -1; /* a tap means nothing here */
        if ((mode & NHA_MODE_CMD) && (cmod & NHA_CLICK_RUN))
            return nha_click_dir(cx, cy, TRUE);
        *x = (coordxy) cx;
        *y = (coordxy) cy;
        *mod = cmod & (CLICK_1 | CLICK_2);
        if (!*mod)
            *mod = CLICK_1;
        return 0;
    }
    return r;
}

/* wait for a key from the UI; handles the app's save request */
static int
nha_getkey(int basemode, coordxy *x, coordxy *y, int *mod)
{
    int r, mode;

    if (program_state.in_moveloop && !player_noted) {
        player_noted = TRUE;
        nha_note_player();
    }
    for (;;) {
        nha_flush();
        mode = basemode;
        if (program_state.in_moveloop
            && program_state.input_state == commandInp) {
            mode |= NHA_MODE_CMD;
            /* after F, m, G, ... a tap is the direction towards it */
            if (nha_prefix_pending())
                mode |= NHA_MODE_DIR;
        } else if (program_state.input_state == getdirInp) {
            mode = NHA_MODE_KEY | NHA_MODE_DIR;
        } else if (program_state.input_state != getposInp
                   && program_state.input_state != commandInp) {
            /* a plain readchar(): no map position wanted */
            mode = NHA_MODE_KEY;
        }
        r = nha_ui_wait_key(mode, (const char *) 0);
        msgs_since_input = 0;
        if (r == NHA_KEY_SAVE || r == NHA_KEY_HANGUP) {
            if ((mode & NHA_MODE_CMD) && !In_tutorial(&u.uz)
                && program_state.something_worth_saving) {
                char k = cmd_from_func(dosave);

                autosaving = TRUE;
                return k ? (int) (unsigned char) k : 'S';
            }
            if (r == NHA_KEY_HANGUP)
                return '\033';
            continue; /* not at a safe point; keep waiting */
        }
        r = nha_xlate(r, mode, x, y, mod);
        if (r < 0)
            continue;
        return r;
    }
}

/* ------------------------------------------------------------------ */
/* window procedures */

static void
android_init_nhwindows(int *argcp UNUSED, char **argv UNUSED)
{
    int i;

    for (i = 0; i < NHA_MAXWIN; i++)
        free_win(&nwins[i]);
    for (i = 0; i < ROWNO * COLNO; i++)
        (&mapcells[0][0])[i] = (uint32_t) ' ';
    map_dirty = TRUE;
    /* map stays LTR; everything else is UTF-8 text laid out by Android */
    iflags.window_inited = TRUE;
    iflags.cbreak = ON;
    iflags.echo = OFF;
    /* on a touch screen "What do you want to eat? [b-f or ?*]" with
       letter buttons alone is unusable: commands that ask for an
       inventory item show a menu of the candidates, with their names */
    iflags.force_invmenu = TRUE;
    port_inited = TRUE;
}

static void
android_player_selection(void)
{
    if (genl_player_setup(0))
        return;
    nh_terminate(EXIT_SUCCESS);
}

static void
android_askname(void)
{
    char buf[BUFSZ];
    int tries = 0;

#ifdef SELECTSAVED
    if (iflags.wc2_selectsaved && !iflags.renameinprogress)
        switch (restore_menu(WIN_ERR)) {
        case -1:
            nh_terminate(EXIT_SUCCESS);
            /*NOTREACHED*/
            break;
        case 0:
            break; /* no game chosen; start new game */
        case 1:
            return; /* svp.plname[] has been set */
        }
#endif
    do {
        static const char who[] = "Who are you? ";
        const char *q = NHL_(who);

        if (!strcmp(q, who) && nhl10n_rtl())
            q = "نام قهرمانت چیست؟ "; /* not in the catalog (tty prompt) */
        if (++tries > 10)
            nh_terminate(EXIT_SUCCESS);
        if (nha_ui_getline(q, buf, (int) sizeof buf)
            < 0) {
            /* cancel: keep asking, a game needs a name */
            buf[0] = '\0';
            continue;
        }
        (void) mungspaces(buf);
    } while (!buf[0]);
    (void) strncpy(svp.plname, buf, sizeof svp.plname - 1);
    svp.plname[sizeof svp.plname - 1] = '\0';
    (void) nhl10n_utf8_trim_partial(svp.plname);
}

static void
android_get_nh_event(void)
{
}

static void
android_exit_nhwindows(const char *str)
{
    nha_flush();
    if (str && *str)
        nha_ui_raw_print(nhl10n_gettext(str));
    iflags.window_inited = FALSE;
}

static void
android_suspend_nhwindows(const char *str UNUSED)
{
}

static void
android_resume_nhwindows(void)
{
}

static winid
android_create_nhwindow(int type)
{
    winid i;

    for (i = 0; i < NHA_MAXWIN; i++)
        if (!nwins[i].used) {
            memset(&nwins[i], 0, sizeof nwins[i]);
            nwins[i].used = TRUE;
            nwins[i].type = type;
            return i;
        }
    panic("android_create_nhwindow: too many windows");
    /*NOTREACHED*/
    return WIN_ERR;
}

static void
android_clear_nhwindow(winid window)
{
    struct nha_win *w = getwin(window);
    int i;

    if (!w)
        return;
    switch (w->type) {
    case NHW_MESSAGE:
        nha_ui_clear_messages();
        break;
    case NHW_MAP:
        for (i = 0; i < ROWNO * COLNO; i++)
            (&mapcells[0][0])[i] = (uint32_t) ' ';
        map_dirty = TRUE;
        break;
    default:
        clear_lines(w);
        break;
    }
}

static void
android_display_nhwindow(winid window, boolean blocking)
{
    struct nha_win *w = getwin(window);

    if (!w)
        return;
    switch (w->type) {
    case NHW_MESSAGE:
        nha_flush();
        if (blocking && msgs_since_input > 0 && !autosaving
            && !program_state.done_hup) {
            (void) nha_ui_wait_key(NHA_MODE_MORE, (const char *) 0);
            msgs_since_input = 0;
        }
        break;
    case NHW_MAP:
    case NHW_STATUS:
        nha_flush();
        break;
    case NHW_MENU:
    case NHW_TEXT:
        if (w->nlines > 0 && !w->menu_started) {
            nha_flush();
            nha_ui_text((const char *) 0, w->nlines,
                        (const char **) w->lines, TRUE);
            msgs_since_input = 0;
        }
        break;
    default:
        break;
    }
}

static void
android_destroy_nhwindow(winid window)
{
    struct nha_win *w = getwin(window);

    if (!w)
        return;
    if (w->type == NHW_TEXT && w->nlines > 0 && !w->menu_started) {
        /* text window destroyed without being displayed: nothing to do */
    }
    if (window == WIN_MESSAGE || window == WIN_MAP || window == WIN_STATUS)
        return; /* the core keeps these */
    free_win(w);
}

static void
android_curs(winid window, int x, int y)
{
    if (window == WIN_MAP) {
        if (x != map_curx || y != map_cury) {
            map_curx = x, map_cury = y;
            map_dirty = TRUE;
        }
    }
}

static void
android_putstr(winid window, int attr, const char *str)
{
    struct nha_win *w = getwin(window);

    if (!str)
        str = "";
    if (!w) {
        nha_ui_raw_print(str);
        return;
    }
    switch (w->type) {
    case NHW_MESSAGE:
        if ((attr & ATR_NOHISTORY) == 0)
            hist_add(str);
        nha_ui_message(str, attr & ~(ATR_URGENT | ATR_NOHISTORY));
        msgs_since_input++;
        break;
    case NHW_STATUS:
        break; /* status comes through status_update */
    case NHW_MAP:
        nha_ui_message(str, attr);
        break;
    default: {
        /* long lines are left to the UI to wrap; embedded newlines
           start new lines */
        const char *nl;

        while ((nl = strchr(str, '\n')) != 0) {
            char tmp[BUFSZ * 2];
            size_t n = (size_t) (nl - str);

            if (n >= sizeof tmp)
                n = sizeof tmp - 1;
            memcpy(tmp, str, n);
            tmp[n] = '\0';
            add_line(w, tmp);
            str = nl + 1;
        }
        add_line(w, str);
        break;
    }
    }
}

static void
android_display_file(const char *fname, boolean complain)
{
    dlb *f;
    char buf[BUFSZ * 2];
    winid win;
    char *cr;

    f = dlb_fopen(fname, "r");
    if (!f) {
        if (complain)
            pline(NHL_("Cannot open \"%s\"."), fname);
        return;
    }
    win = android_create_nhwindow(NHW_TEXT);
    while (dlb_fgets(buf, (int) sizeof buf, f)) {
        if ((cr = strchr(buf, '\n')) != 0)
            *cr = '\0';
        if ((cr = strchr(buf, '\r')) != 0)
            *cr = '\0';
        add_line(&nwins[win], buf);
    }
    (void) dlb_fclose(f);
    android_display_nhwindow(win, TRUE);
    free_win(&nwins[win]);
}

static void
android_start_menu(winid window, unsigned long mbehavior)
{
    struct nha_win *w = getwin(window);

    if (!w)
        return;
    clear_items(w);
    clear_lines(w);
    w->menu_started = TRUE;
    w->mbehavior = mbehavior;
}

static void
android_add_menu(winid window, const glyph_info *glyphinfo,
                 const ANY_P *identifier, char ch, char gch, int attr,
                 int clr, const char *str, unsigned int itemflags)
{
    struct nha_win *w = getwin(window);
    struct nha_menuitem *it;

    if (!w)
        return;
    if (w->nitems >= w->maxitems) {
        int nmax = w->maxitems ? w->maxitems * 2 : 32;
        struct nha_menuitem *ni = (struct nha_menuitem *) alloc(
            nmax * sizeof(struct nha_menuitem));

        if (w->items) {
            memcpy(ni, w->items, w->nitems * sizeof(struct nha_menuitem));
            free(w->items);
        }
        w->items = ni;
        w->maxitems = nmax;
    }
    it = &w->items[w->nitems++];
    memset(it, 0, sizeof *it);
    it->id = *identifier;
    it->accel = (unsigned char) ch;
    it->gaccel = (unsigned char) gch;
    it->attr = attr;
    it->color = clr;
    it->itemflags = itemflags;
    it->glyphcell = (glyphinfo && glyphinfo->glyph != NO_GLYPH
                     && glyphinfo->glyph != GLYPH_NOTHING)
                        ? glyph_cell(glyphinfo) : 0;
    it->text = nha_strdup(str);
}

static void
android_end_menu(winid window, const char *prompt)
{
    struct nha_win *w = getwin(window);
    int i;
    char next = 'a';

    if (!w)
        return;
    if (w->prompt)
        free(w->prompt), w->prompt = 0;
    if (prompt && *prompt)
        w->prompt = nha_strdup(prompt);
    /* assign accelerators like tty does, so keyboard users can type them */
    for (i = 0; i < w->nitems; i++) {
        struct nha_menuitem *it = &w->items[i];

        if (it->id.a_void == 0 || it->accel)
            continue;
        if (next == 0)
            continue;
        it->accel = next;
        if (next == 'z')
            next = 'A';
        else if (next == 'Z')
            next = 0;
        else
            next++;
    }
}

static int
android_select_menu(winid window, int how, menu_item **menu_list)
{
    struct nha_win *w = getwin(window);
    const char **texts;
    int *accels, *flags, *sel;
    uint32_t *glyphs;
    int i, n, cnt = 0;

    *menu_list = (menu_item *) 0;
    if (!w)
        return -1;
    if (!w->menu_started) {
        /* a menu window used for text */
        android_display_nhwindow(window, TRUE);
        return (how == PICK_NONE) ? 0 : -1;
    }
    n = w->nitems;
    nha_flush();
    texts = (const char **) alloc((n + 1) * sizeof(char *));
    accels = (int *) alloc((n + 1) * sizeof(int));
    flags = (int *) alloc((n + 1) * sizeof(int));
    glyphs = (uint32_t *) alloc((n + 1) * sizeof(uint32_t));
    sel = (int *) alloc((n + 1) * sizeof(int));
    for (i = 0; i < n; i++) {
        struct nha_menuitem *it = &w->items[i];
        int f = 0;

        texts[i] = it->text;
        accels[i] = it->accel;
        if (it->id.a_void != 0)
            f |= NHA_MI_SELECTABLE;
        else if (it->attr != ATR_NONE)
            f |= NHA_MI_HEADING;
        if (it->itemflags & MENU_ITEMFLAGS_SELECTED)
            f |= NHA_MI_PRESELECTED;
        f |= (it->attr & 0xFF) << NHA_MI_ATTR_SHIFT;
        f |= ((it->color & 0xF) << 16) | (it->color != NO_COLOR ? 1 << 20
                                                                 : 0);
        flags[i] = f;
        glyphs[i] = it->glyphcell;
    }
    i = nha_ui_select_menu(w->prompt, how, n, texts, accels, flags, glyphs,
                           sel);
    msgs_since_input = 0;
    if (i > 0 && how != PICK_NONE) {
        int k;

        *menu_list = (menu_item *) alloc(i * sizeof(menu_item));
        for (k = 0; k < i; k++) {
            int idx = sel[k];

            if (idx < 0 || idx >= n
                || w->items[idx].id.a_void == 0)
                continue;
            (*menu_list)[cnt].item = w->items[idx].id;
            (*menu_list)[cnt].count = -1L;
            (*menu_list)[cnt].itemflags = MENU_ITEMFLAGS_NONE;
            cnt++;
        }
        if (!cnt) {
            free(*menu_list);
            *menu_list = (menu_item *) 0;
        }
    } else {
        cnt = (i < 0) ? -1 : 0;
    }
    free(texts), free(accels), free(flags), free(glyphs), free(sel);
    return cnt;
}

static char
android_message_menu(char let, int how, const char *mesg)
{
    return genl_message_menu(let, how, mesg);
}

static void
android_mark_synch(void)
{
    nha_flush();
}

static void
android_wait_synch(void)
{
    nha_flush();
}

#ifdef CLIPPING
static void
android_cliparound(int x UNUSED, int y UNUSED)
{
    /* the UI keeps the cursor (hero) in view */
}
#endif

static void
android_print_glyph(winid window, coordxy x, coordxy y,
                    const glyph_info *glyphinfo,
                    const glyph_info *bkglyphinfo UNUSED)
{
    if (window != WIN_MAP || x < 0 || x >= COLNO || y < 0 || y >= ROWNO)
        return;
    mapcells[y][x] = glyph_cell(glyphinfo);
    map_dirty = TRUE;
}

static void
android_raw_print(const char *str)
{
    /* NetHack-FA: end-of-game lines (topten, "Be seeing you...") come
       through here; translate them like any other shown text */
    nha_ui_raw_print(str ? nhl10n_gettext(str) : "");
}

static void
android_raw_print_bold(const char *str)
{
    nha_ui_raw_print(str ? nhl10n_gettext(str) : "");
}

static int
android_nhgetch(void)
{
    return nha_getkey(NHA_MODE_KEY, (coordxy *) 0, (coordxy *) 0,
                      (int *) 0);
}

static int
android_nh_poskey(coordxy *x, coordxy *y, int *mod)
{
    return nha_getkey(NHA_MODE_POS, x, y, mod);
}

static void
android_nhbell(void)
{
    nha_ui_bell();
}

static int
android_doprev_message(void)
{
    const char **lines;
    int i, k, start;

    if (!msghist_n)
        return 0;
    lines = (const char **) alloc(msghist_n * sizeof(char *));
    start = (msghist_next - msghist_n + NHA_MSGHIST) % NHA_MSGHIST;
    for (i = 0, k = start; i < msghist_n; i++, k = (k + 1) % NHA_MSGHIST)
        lines[i] = msghist[k];
    nha_ui_text(NHL_("Message History"), msghist_n, lines, TRUE);
    free(lines);
    return 0;
}

static char
android_yn_function(const char *query, const char *resp, char def)
{
    int c;
    char qbuf[BUFSZ];

    if (autosaving) {
        /* saving for the app: confirm "Really save?" only; any other
           question asked on the way gets its default answer (or no) */
        const char *rs = nhl10n_gettext("Really save?");

        if (query && (strstr(query, "Really save?")
                      || (rs && *rs && strstr(query, rs))))
            return 'y';
        if (def)
            return def;
        return (resp && strchr(resp, 'n')) ? 'n' : '\033';
    }
    if (program_state.done_hup)
        return '\033';
    Strcpy(qbuf, query ? query : "");
    nha_flush();
    if ((!resp || !*resp) && program_state.input_state == getdirInp) {
        /* getdir(): "In what direction?" waits for a direction key, a
           direction-pad code or a map tap; the UI shows its direction
           pad with the question */
        for (;;) {
            nha_flush();
            c = nha_ui_wait_key(NHA_MODE_KEY | NHA_MODE_DIR, qbuf);
            msgs_since_input = 0;
            if (c == NHA_KEY_SAVE)
                continue;
            if (c == NHA_KEY_HANGUP) {
                c = '\033';
                break;
            }
            c = nha_xlate(c, NHA_MODE_KEY | NHA_MODE_DIR, (coordxy *) 0,
                          (coordxy *) 0, (int *) 0);
            if (c >= 0)
                break;
        }
        goto answered;
    }
    for (;;) {
        c = nha_ui_yn(qbuf, resp, (unsigned char) def);
        msgs_since_input = 0;
        if (c == NHA_KEY_SAVE)
            continue;
        if (c == NHA_KEY_HANGUP)
            c = '\033';
        if (c < 0 || c >= NHA_KEY_DIR) {
            /* a map tap or the direction pad never answers a question:
               ask again (a direction pad 'y' must not mean yes) */
            continue;
        }
        if (!resp || !*resp)
            break; /* any key */
        if (c == '\033') {
            if (strchr(resp, 'q'))
                c = 'q';
            else if (strchr(resp, 'n'))
                c = 'n';
            else
                c = def;
            break;
        }
        if (c == '\n' || c == '\r' || c == ' ') {
            if (def) {
                c = def;
                break;
            }
            android_nhbell(); /* no default: tell the player, ask again */
            continue;
        }
        if (c > 0 && c < 0x100 && strchr(resp, c))
            break;
        if (c > 0 && c < 0x100 && strchr(resp, lowc(c))) {
            c = lowc(c);
            break;
        }
    }
answered:
    /* keep the question and answer in the message history (tty shows
       them in the message window) */
    if (c > ' ' && c < 0x7F) {
        char hbuf[BUFSZ + 4];
        char tmp[BUFSZ];

        nhl10n_utf8_ellipsize(tmp, sizeof tmp, qbuf, strlen(qbuf), 0);
        Snprintf(hbuf, sizeof hbuf, "%s %c", tmp, c);
        hist_add(hbuf);
    }
    return (char) c;
}

static void
android_getlin(const char *prompt, char *outbuf)
{
    char buf[BUFSZ];

    if (program_state.done_hup) {
        Strcpy(outbuf, "\033");
        return;
    }
    nha_flush();
    if (nha_ui_getline(prompt ? prompt : "", buf, (int) sizeof buf) < 0) {
        Strcpy(outbuf, "\033");
    } else {
        buf[BUFSZ - 1] = '\0';
        (void) nhl10n_utf8_trim_partial(buf);
        Strcpy(outbuf, buf);
    }
    msgs_since_input = 0;
}

static int
android_get_ext_cmd(void)
{
    /* NetHack-FA: one menu of every extended command, each shown by its
       Persian description with its #name; the generic extcmd_via_menu()
       picks by the English first letters, which a Persian player cannot
       use */
    winid win;
    anything any;
    menu_item *pick = (menu_item *) 0;
    const struct ext_func_tab *efp;
    char buf[BUFSZ];
    int n, ret = -1;

    win = create_nhwindow(NHW_MENU);
    start_menu(win, MENU_BEHAVE_STANDARD);
    for (efp = extcmdlist; efp->ef_txt; efp++) {
        if ((efp->flags & (CMD_NOT_AVAILABLE | INTERNALCMD))
            || !(efp->flags & AUTOCOMPLETE)
            || (!wizard && (efp->flags & WIZMODECMD)))
            continue;
        if (!strcmp(efp->ef_txt, "?"))
            continue; /* the menu itself lists them all */
        Snprintf(buf, sizeof buf, "%s  \xe2\x81\xa6#%s\xe2\x81\xa9",
                 nhl10n_gettext(efp->ef_desc), efp->ef_txt);
        (void) nhl10n_utf8_trim_partial(buf);
        any = cg.zeroany;
        any.a_int = (int) (efp - extcmdlist) + 1;
        add_menu(win, &nul_glyphinfo, &any, 0, 0, ATR_NONE, NO_COLOR, buf,
                 MENU_ITEMFLAGS_NONE);
    }
    end_menu(win, nhl10n_gettext("More commands"));
    n = select_menu(win, PICK_ONE, &pick);
    destroy_nhwindow(win);
    if (n > 0 && pick) {
        ret = pick[0].item.a_int - 1;
        free((genericptr_t) pick);
    }
    return ret;
}

static void
android_number_pad(int state UNUSED)
{
}

static void
android_delay_output(void)
{
    nha_flush();
    if (!autosaving)
        usleep(30000);
}

static void
android_preference_update(const char *pref UNUSED)
{
    map_dirty = TRUE;
}

static char *
android_getmsghistory(boolean init)
{
    static char buf[BUFSZ];
    int start;

    if (init)
        msghist_iter = 0;
    if (msghist_iter < 0 || msghist_iter >= msghist_n) {
        msghist_iter = -1;
        return (char *) 0;
    }
    start = (msghist_next - msghist_n + NHA_MSGHIST) % NHA_MSGHIST;
    Strcpy(buf, "");
    (void) strncat(buf, msghist[(start + msghist_iter) % NHA_MSGHIST],
                   BUFSZ - 1);
    (void) nhl10n_utf8_trim_partial(buf);
    msghist_iter++;
    return buf;
}

static void
android_putmsghistory(const char *msg, boolean restoring UNUSED)
{
    if (msg)
        hist_add(msg);
}

static void
android_status_init(void)
{
    int i;

    for (i = 0; i < MAXBLSTATS; i++) {
        stat_vals[i][0] = '\0';
        stat_fmt[i] = 0;
        stat_active[i] = FALSE;
    }
    stat_cond = 0L;
    WIN_STATUS = android_create_nhwindow(NHW_STATUS);
}

static void
android_status_finish(void)
{
}

static void
android_status_enablefield(int fieldidx, const char *nm UNUSED,
                           const char *fmt, boolean enable)
{
    if (fieldidx < 0 || fieldidx >= MAXBLSTATS)
        return;
    stat_fmt[fieldidx] = fmt;
    stat_active[fieldidx] = enable;
    stat_dirty = TRUE;
}

DISABLE_WARNING_FORMAT_NONLITERAL

static void
android_status_update(int idx, genericptr_t ptr, int chg UNUSED,
                      int percent, int color UNUSED,
                      unsigned long *colormasks UNUSED)
{
    if (idx == BL_FLUSH || idx == BL_RESET) {
        stat_dirty = TRUE;
        return; /* sent on the next flush (before input) */
    }
    if (idx < 0 || idx >= MAXBLSTATS)
        return;
    if (idx == BL_CONDITION) {
        stat_cond = ptr ? *(long *) ptr : 0L;
    } else {
        const char *text = ptr ? (const char *) ptr : "";

        Snprintf(stat_vals[idx], sizeof stat_vals[idx],
                 stat_fmt[idx] ? stat_fmt[idx] : "%s", text);
        (void) nhl10n_utf8_trim_partial(stat_vals[idx]);
        if (idx == BL_HP)
            stat_hp = atol(text);
        else if (idx == BL_HPMAX)
            stat_hpmax = atol(text);
        if (stat_hp >= 0 && stat_hpmax > 0)
            stat_hp_pct = (int) ((stat_hp * 100L) / stat_hpmax);
        else if (idx == BL_HP && percent > 0)
            stat_hp_pct = percent;
    }
    stat_dirty = TRUE;
}

RESTORE_WARNING_FORMAT_NONLITERAL

static void
android_update_inventory(int arg UNUSED)
{
}

static win_request_info *
android_ctrl_nhwindow(winid window UNUSED, int request UNUSED,
                      win_request_info *wri)
{
    return wri;
}

/* reset port state; called before a new run of the game */
void
nha_port_reset(void)
{
    int i;

    for (i = 0; i < NHA_MAXWIN; i++)
        if (nwins[i].used)
            free_win(&nwins[i]);
    for (i = 0; i < NHA_MSGHIST; i++)
        if (msghist[i])
            free(msghist[i]), msghist[i] = 0;
    msghist_n = msghist_next = 0;
    msghist_iter = -1;
    autosaving = FALSE;
    port_inited = FALSE;
    player_noted = FALSE;
}

/* the hero's name, so the app can restore the same game next time */
void
nha_note_player(void)
{
    if (*svp.plname)
        nha_ui_player(svp.plname);
}

struct window_procs android_procs = {
    WPID(android),
    (0 | WC_COLOR | WC_HILITE_PET | WC_ASCII_MAP | WC_INVERSE
     | WC_EIGHT_BIT_IN | WC_MOUSE_SUPPORT),
    (0
#if defined(SELECTSAVED)
     | WC2_SELECTSAVED
#endif
     | WC2_DARKGRAY | WC2_FLUSH_STATUS | WC2_RESET_STATUS
     | WC2_SUPPRESS_HIST | WC2_URGENT_MESG | WC2_SOFTKEYBOARD),
    { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 },
    android_init_nhwindows, android_player_selection, android_askname,
    android_get_nh_event, android_exit_nhwindows, android_suspend_nhwindows,
    android_resume_nhwindows, android_create_nhwindow,
    android_clear_nhwindow, android_display_nhwindow,
    android_destroy_nhwindow, android_curs, android_putstr, genl_putmixed,
    android_display_file, android_start_menu, android_add_menu,
    android_end_menu, android_select_menu, android_message_menu,
    android_mark_synch, android_wait_synch,
#ifdef CLIPPING
    android_cliparound,
#endif
#ifdef POSITIONBAR
    donull,
#endif
    android_print_glyph, android_raw_print, android_raw_print_bold,
    android_nhgetch, android_nh_poskey, android_nhbell,
    android_doprev_message, android_yn_function, android_getlin,
    android_get_ext_cmd, android_number_pad, android_delay_output,
#ifdef CHANGE_COLOR
    donull, donull,
#endif
    genl_outrip, android_preference_update, android_getmsghistory,
    android_putmsghistory, android_status_init, android_status_finish,
    android_status_enablefield, android_status_update,
    genl_can_suspend_no, android_update_inventory, android_ctrl_nhwindow,
};

/* ------------------------------------------------------------------ */
/* what sys/share/unixtty.c provides for the tty port */

void
gettty(void)
{
}

void
settty(const char *s)
{
    if (s && *s)
        nha_ui_raw_print(s);
}

void
setftty(void)
{
}

void
intron(void)
{
}

void
introff(void)
{
}

void
linux_mapon(void)
{
}

void
linux_mapoff(void)
{
}

int
dosuspend(void)
{
    return 0; /* no job control on Android */
}

void
check_linux_console(void)
{
}

void
init_linux_cons(void)
{
}

DISABLE_WARNING_FORMAT_NONLITERAL

ATTRNORETURN void
error(const char *s, ...)
{
    va_list the_args;
    char buf[BUFSZ];

    va_start(the_args, s);
    (void) vsnprintf(buf, sizeof buf, s, the_args);
    va_end(the_args);
    nha_log("error: %s", buf);
    nha_ui_raw_print(buf);
    exit(EXIT_FAILURE);
}

RESTORE_WARNING_FORMAT_NONLITERAL

#endif /* ANDROID_GRAPHICS */
/*winandroid.c*/
