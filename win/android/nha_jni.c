/* NetHack-FA 5.0.0	nha_jni.c	JNI glue for the Android window port */
/* Copyright (c) NetHack-FA contributors, 2026.                          */
/* NetHack may be freely redistributed.  See license for details.        */

/*
 * Java side: ir.ahuracode.nethackfa.core.NetHackNative (entry points) and
 * ir.ahuracode.nethackfa.core.NativeUi (callbacks, implemented by the app
 * and by the JVM tests).  The game runs inside NetHackNative.run() on a
 * thread the app owns; every callback is made from that thread.
 *
 * Strings go both ways as byte[] holding UTF-8, not as jstring: JNI's
 * "modified UTF-8" differs from real UTF-8 and the game text is real UTF-8.
 *
 * The game ends by calling exit(); the core is compiled with
 * -Dexit=nha_exit so that call lands here and returns from run() to Java
 * instead of killing the app's process.
 */

#include <jni.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#ifndef NHA_HOST
#include <android/log.h>
#endif

#include "winandroid.h"

#define NHA_CLASS_UI "ir/ahuracode/nethackfa/core/NativeUi"

static JNIEnv *genv;      /* game thread's env */
static jobject gui;       /* NativeUi global ref */
static jmp_buf exit_jmp;
static int exit_status;
static int in_game = 0;

static jmethodID m_map, m_message, m_clear, m_status, m_waitkey, m_yn,
    m_getline, m_menu, m_text, m_raw, m_player, m_bell;
static jclass c_bytearr;

extern int nha_unix_main(int, char **);

void
nha_log(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
#ifdef NHA_HOST
    fprintf(stderr, "[nethackfa] ");
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
#else
    __android_log_vprint(ANDROID_LOG_INFO, "nethackfa", fmt, ap);
#endif
    va_end(ap);
}

/* the game's exit(); see the header comment */
void nha_exit(int status) __attribute__((noreturn));
void
nha_exit(int status)
{
    if (in_game) {
        exit_status = status;
        longjmp(exit_jmp, 1);
    }
    nha_log("exit(%d) outside the game; aborting", status);
    abort();
}

static void
check_exc(const char *where)
{
    if ((*genv)->ExceptionCheck(genv)) {
        nha_log("Java exception in %s", where);
        (*genv)->ExceptionDescribe(genv);
        (*genv)->ExceptionClear(genv);
    }
}

static jbyteArray
bytes(const char *s)
{
    jsize n;
    jbyteArray a;

    if (!s)
        return (jbyteArray) 0;
    n = (jsize) strlen(s);
    a = (*genv)->NewByteArray(genv, n);
    if (a && n)
        (*genv)->SetByteArrayRegion(genv, a, 0, n, (const jbyte *) s);
    return a;
}

static jobjectArray
byte_arrays(const char **v, int n)
{
    jobjectArray arr = (*genv)->NewObjectArray(genv, n, c_bytearr, 0);
    int i;

    for (i = 0; arr && i < n; i++) {
        jbyteArray b = bytes(v[i] ? v[i] : "");

        (*genv)->SetObjectArrayElement(genv, arr, i, b);
        (*genv)->DeleteLocalRef(genv, b);
    }
    return arr;
}

static void
del(jobject o)
{
    if (o)
        (*genv)->DeleteLocalRef(genv, o);
}

/* ---- winandroid.h implementation ----------------------------------- */

void
nha_ui_map(const uint32_t *cells, int cols, int rows, int curx, int cury)
{
    jintArray a = (*genv)->NewIntArray(genv, cols * rows);

    if (!a)
        return;
    (*genv)->SetIntArrayRegion(genv, a, 0, cols * rows, (const jint *) cells);
    (*genv)->CallVoidMethod(genv, gui, m_map, a, cols, rows, curx, cury);
    check_exc("onMap");
    del(a);
}

void
nha_ui_message(const char *s, int attr)
{
    jbyteArray b = bytes(s);

    (*genv)->CallVoidMethod(genv, gui, m_message, b, attr);
    check_exc("onMessage");
    del(b);
}

void
nha_ui_clear_messages(void)
{
    (*genv)->CallVoidMethod(genv, gui, m_clear);
    check_exc("onClearMessages");
}

void
nha_ui_status(const char **lines, int nlines, int hp_percent)
{
    jobjectArray a = byte_arrays(lines, nlines);

    (*genv)->CallVoidMethod(genv, gui, m_status, a, hp_percent);
    check_exc("onStatus");
    del(a);
}

int
nha_ui_wait_key(int mode, const char *prompt)
{
    jbyteArray b = bytes(prompt);
    jint r = (*genv)->CallIntMethod(genv, gui, m_waitkey, mode, b);

    check_exc("waitKey");
    del(b);
    return (int) r;
}

int
nha_ui_yn(const char *query, const char *choices, int def)
{
    jbyteArray q = bytes(query), c = bytes(choices);
    jint r = (*genv)->CallIntMethod(genv, gui, m_yn, q, c, def);

    check_exc("yesNo");
    del(q), del(c);
    return (int) r;
}

int
nha_ui_getline(const char *prompt, char *out, int outsz)
{
    jbyteArray p = bytes(prompt);
    jbyteArray r = (jbyteArray) (*genv)->CallObjectMethod(genv, gui,
                                                         m_getline, p);
    int ret = -1;

    check_exc("getLine");
    del(p);
    if (r) {
        jsize n = (*genv)->GetArrayLength(genv, r);

        if (n > outsz - 1)
            n = outsz - 1;
        (*genv)->GetByteArrayRegion(genv, r, 0, n, (jbyte *) out);
        out[n] = '\0';
        del(r);
        ret = 0;
    } else if (outsz > 0) {
        out[0] = '\0';
    }
    return ret;
}

int
nha_ui_select_menu(const char *prompt, int how, int n, const char **texts,
                   const int *accels, const int *flags,
                   const uint32_t *glyphs, int *sel)
{
    jbyteArray p = bytes(prompt);
    jobjectArray t = byte_arrays(texts, n);
    jintArray a = (*genv)->NewIntArray(genv, n), f = (*genv)->NewIntArray(
                                                    genv, n),
              g = (*genv)->NewIntArray(genv, n);
    jintArray r;
    int cnt = -1;

    (*genv)->SetIntArrayRegion(genv, a, 0, n, (const jint *) accels);
    (*genv)->SetIntArrayRegion(genv, f, 0, n, (const jint *) flags);
    (*genv)->SetIntArrayRegion(genv, g, 0, n, (const jint *) glyphs);
    r = (jintArray) (*genv)->CallObjectMethod(genv, gui, m_menu, p, how, t,
                                              a, f, g);
    check_exc("selectMenu");
    if (r) {
        jsize k = (*genv)->GetArrayLength(genv, r);

        if (k > n)
            k = n;
        (*genv)->GetIntArrayRegion(genv, r, 0, k, (jint *) sel);
        cnt = (int) k;
        del(r);
    }
    del(p), del(t), del(a), del(f), del(g);
    return cnt;
}

void
nha_ui_text(const char *title, int n, const char **lines, int blocking)
{
    jbyteArray t = bytes(title);
    jobjectArray l = byte_arrays(lines, n);

    (*genv)->CallVoidMethod(genv, gui, m_text, t, l,
                            blocking ? JNI_TRUE : JNI_FALSE);
    check_exc("showText");
    del(t), del(l);
}

void
nha_ui_raw_print(const char *s)
{
    nha_log("raw_print: %s", s ? s : "");
    if (!genv || !gui)
        return;
    {
        jbyteArray b = bytes(s ? s : "");

        (*genv)->CallVoidMethod(genv, gui, m_raw, b);
        check_exc("rawPrint");
        del(b);
    }
}

void
nha_ui_player(const char *name)
{
    jbyteArray b = bytes(name);

    (*genv)->CallVoidMethod(genv, gui, m_player, b);
    check_exc("onPlayer");
    del(b);
}

void
nha_ui_bell(void)
{
    (*genv)->CallVoidMethod(genv, gui, m_bell);
    check_exc("bell");
}

/* ---- entry points ---------------------------------------------------- */

static int
cache_ids(JNIEnv *env, jobject ui)
{
    jclass c = (*env)->GetObjectClass(env, ui);
    jclass ba = (*env)->FindClass(env, "[B");

    if (!c || !ba)
        return 0;
    c_bytearr = (jclass) (*env)->NewGlobalRef(env, ba);
#define M(v, name, sig)                                     \
    if (!(v = (*env)->GetMethodID(env, c, name, sig))) {    \
        nha_log("NativeUi method %s%s missing", name, sig); \
        return 0;                                           \
    }
    M(m_map, "onMap", "([IIIII)V");
    M(m_message, "onMessage", "([BI)V");
    M(m_clear, "onClearMessages", "()V");
    M(m_status, "onStatus", "([[BI)V");
    M(m_waitkey, "waitKey", "(I[B)I");
    M(m_yn, "yesNo", "([B[BI)I");
    M(m_getline, "getLine", "([B)[B");
    M(m_menu, "selectMenu", "([BI[[B[I[I[I)[I");
    M(m_text, "showText", "([B[[BZ)V");
    M(m_raw, "rawPrint", "([B)V");
    M(m_player, "onPlayer", "([B)V");
    M(m_bell, "bell", "()V");
#undef M
    (*env)->DeleteLocalRef(env, c);
    (*env)->DeleteLocalRef(env, ba);
    return 1;
}

static void
ensure_dir(const char *d)
{
    (void) mkdir(d, 0700);
}

/*
 * int NetHackNative.run(String dataDir, NativeUi ui, String[] args)
 * dataDir holds nhdat, sysconf, symbols, nhl10n-fa.mo, license, the
 * nethackrc and the save/ directory; it is also HOME.  Returns the exit
 * status the game ended with.  The core keeps global state, so the app
 * runs one game per process.
 */
JNIEXPORT jint JNICALL
Java_ir_ahuracode_nethackfa_core_NetHackNative_run(JNIEnv *env,
                                                   jclass clazz,
                                                   jstring jdir, jobject ui,
                                                   jobjectArray jargs)
{
    static int ran = 0;
    const char *dir;
    char rc[1024], save[1024];
    char *argv[32];
    int argc = 0, i, n;

    (void) clazz;
    if (ran) {
        nha_log("run() called twice in one process");
        return -2;
    }
    ran = 1;
    genv = env;
    gui = (*env)->NewGlobalRef(env, ui);
    if (!cache_ids(env, ui))
        return -3;

    dir = (*env)->GetStringUTFChars(env, jdir, 0);
    setenv("NETHACKDIR", dir, 1);
    setenv("HOME", dir, 1);
    setenv("USER", "player", 1);
    snprintf(rc, sizeof rc, "%s/nethackrc", dir);
    setenv("NETHACKOPTIONS", "", 1);
    unsetenv("NETHACKOPTIONS");
    if (access(rc, R_OK) == 0) {
        char opt[1100];

        snprintf(opt, sizeof opt, "@%s", rc);
        setenv("NETHACKOPTIONS", opt, 1);
    }
    snprintf(save, sizeof save, "%s/save", dir);
    ensure_dir(save);
    {
        /* what 'make install' creates empty in the playground */
        static const char *const empties[] = {
            "perm", "record", "logfile", "xlogfile", "livelog", 0
        };
        int k;

        for (k = 0; empties[k]; k++) {
            char p[1100];
            FILE *f;

            snprintf(p, sizeof p, "%s/%s", dir, empties[k]);
            if (access(p, F_OK) != 0 && (f = fopen(p, "a")) != 0)
                fclose(f);
        }
    }
    if (chdir(dir) != 0)
        nha_log("chdir(%s) failed", dir);
    (*env)->ReleaseStringUTFChars(env, jdir, dir);

    argv[argc++] = strdup("nethack");
    n = jargs ? (*env)->GetArrayLength(env, jargs) : 0;
    for (i = 0; i < n && argc < 30; i++) {
        jstring s = (jstring) (*env)->GetObjectArrayElement(env, jargs, i);
        const char *cs = (*env)->GetStringUTFChars(env, s, 0);

        argv[argc++] = strdup(cs);
        (*env)->ReleaseStringUTFChars(env, s, cs);
        (*env)->DeleteLocalRef(env, s);
    }
    argv[argc] = 0;

    nha_port_reset();
    exit_status = 0;
    in_game = 1;
    if (setjmp(exit_jmp) == 0) {
        (void) nha_unix_main(argc, argv);
        exit_status = 0;
    }
    in_game = 0;
    nha_log("game ended, status %d", exit_status);
    return exit_status;
}

JNIEXPORT jstring JNICALL
Java_ir_ahuracode_nethackfa_core_NetHackNative_version(JNIEnv *env,
                                                       jclass clazz)
{
    (void) clazz;
    return (*env)->NewStringUTF(env, "NetHack-FA 5.0.0 (android window port)");
}
