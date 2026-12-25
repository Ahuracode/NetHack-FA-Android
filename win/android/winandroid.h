/* NetHack-FA 5.0.0	winandroid.h	Android window port: UI bridge */
/* Copyright (c) NetHack-FA contributors, 2026.                       */
/* NetHack may be freely redistributed.  See license for details.     */

#ifndef WINANDROID_H
#define WINANDROID_H

/*
 * The window port (winandroid.c) keeps the game-side state (map cells,
 * menus, text windows, message history, status fields) and talks to the
 * user interface only through the functions below.  nha_jni.c implements
 * them with JNI calls into the Kotlin UI (ir.ahuracode.nethackfa.core.
 * NativeUi); the same file is built on a desktop host against the JDK so
 * a JVM test can drive the real port without an emulator.
 *
 * All strings are UTF-8 (catalog translations are validated UTF-8).  The
 * port never reorders text: bidi and shaping are done by Android's text
 * stack (StaticLayout/TextView) on the Kotlin side; the map is drawn cell
 * by cell, so it always stays left-to-right.
 */

#include <stdint.h>

/* map cell: Unicode code point | color << 21 | flags */
#define NHA_CELL_CP_MASK 0x1FFFFF
#define NHA_CELL_COLOR_SHIFT 21 /* 4 bits, CLR_BLACK..CLR_WHITE */
#define NHA_CELL_INVERSE (1 << 25) /* pet / detected highlight */
#define NHA_CELL_UNDERLINE (1 << 26) /* object pile */
#define NHA_CELL_HERO (1 << 27)

/* nha_ui_wait_key() modes */
#define NHA_MODE_KEY 0   /* any key (map taps become directions) */
#define NHA_MODE_POS 1   /* key or map tap (nh_poskey) */
#define NHA_MODE_MORE 2  /* acknowledge messages (--More--) */
#define NHA_MODE_CMD 0x10 /* flag: the game waits for a command */
#define NHA_MODE_DIR 0x20 /* flag: the game waits for a direction */
#define NHA_MODE_BASE(m) ((m) & 0x0F)

/* nha_ui_wait_key() results: key >= 0; a map tap is negative:
   -(1 + (x | y << 8 | mod << 16)), mod = CLICK_1 or CLICK_2 */
#define NHA_KEY_SAVE 0x10000 /* UI asks for save (app going away) */
#define NHA_KEY_HANGUP 0x10001 /* UI is gone: save if possible, quit */

/* a direction from the UI's direction pad, independent of number_pad:
   NHA_KEY_DIR | (dx + 1) | (dy + 1) << 2 | run << 4 (dx = dy = 0: self);
   the port turns it into the movement key of the current key set */
#define NHA_KEY_DIR 0x10100
#define NHA_KEY_DIR_RUN 0x10
/* extra click flag (with CLICK_1/CLICK_2): run towards the tapped cell */
#define NHA_CLICK_RUN 4

/* A map tap is resolved by the port, which knows where the hero is:
   - at the command prompt it is a click (travel, move, attack, ...), or,
     after a prefix (F, m, G) or with NHA_CLICK_RUN, the direction
     towards the tapped cell;
   - in getpos() it picks that cell;
   - at a direction prompt ("In what direction?", reported as
     NHA_MODE_KEY | NHA_MODE_DIR with the question as prompt) it is the
     direction towards the cell (the hero's own cell: self);
   - anywhere else it is ignored. */

/* menu item flags passed to nha_ui_select_menu() */
#define NHA_MI_SELECTABLE 1
#define NHA_MI_PRESELECTED 2
#define NHA_MI_HEADING 4 /* attr bold/inverse non-selectable line */
#define NHA_MI_ATTR_SHIFT 8

void nha_ui_map(const uint32_t *cells, int cols, int rows, int curx,
                int cury);
void nha_ui_message(const char *s, int attr);
void nha_ui_clear_messages(void);
void nha_ui_status(const char **lines, int nlines, int hp_percent);
int nha_ui_wait_key(int mode, const char *prompt);
int nha_ui_yn(const char *query, const char *choices, int def);
/* returns 0 and fills out (UTF-8, NUL-terminated), or -1 on cancel */
int nha_ui_getline(const char *prompt, char *out, int outsz);
/* returns the number of selected items written to sel[] (indices into
   texts[]), or -1 when the menu was cancelled */
int nha_ui_select_menu(const char *prompt, int how, int n,
                       const char **texts, const int *accels,
                       const int *flags, const uint32_t *glyphs,
                       int *sel);
void nha_ui_text(const char *title, int n, const char **lines,
                 int blocking);
void nha_ui_raw_print(const char *s);
void nha_ui_player(const char *name);
void nha_ui_bell(void);
void nha_log(const char *fmt, ...);

/* winandroid.c, used by nha_jni.c */
extern void nha_port_reset(void);

#endif /* WINANDROID_H */
