/* NetHack-FA for Android: run libnethackfa.so without a Java VM.
 *
 *   fakejni <path/to/libnethackfa.so> <dataDir> new|restore <name> <keys>
 *
 * A minimal C implementation of the JNI functions win/android/nha_jni.c
 * uses, plus a scripted player (the same policy as the JVM test's
 * ScriptUi).  It lets the very library packed in the APK (built with the
 * NDK, linked against bionic) be exercised on a machine without an
 * emulator: build this file with the NDK too and start it through an
 * Android runtime linker (sys/android/test/run-bionic.sh).  It also builds
 * against glibc for a quick check of a host build of the library.
 *
 * Output: one event per line (MSG:, STATUS:, MENU:, ITEM:, YN:, LINE:,
 * TEXT:, MAP:, KEY:, PLAYER:, EXIT:), like HostScript.
 */
#include <dlfcn.h>
#include <jni.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __ANDROID__
typedef struct JNINativeInterface Iface;
#else
typedef struct JNINativeInterface_ Iface;
#endif

enum otype { O_CLASS, O_BYTES, O_INTS, O_OBJARR, O_STRING, O_UI };
struct obj {
    enum otype t;
    int len;
    void *data; /* bytes / ints / struct obj ** */
};

static struct obj ui_obj = { O_UI, 0, 0 };
static struct obj ui_class = { O_CLASS, 0, 0 };
static struct obj bytearr_class = { O_CLASS, 0, 0 };

static const char *script;
static int script_pos;
static const char *hero;
static int command_waits;
static int more_count;
static int cols, rows;
static int *lastmap;

static struct obj *
mk(enum otype t, int len, size_t elsz)
{
    struct obj *o = calloc(1, sizeof *o);

    o->t = t;
    o->len = len;
    o->data = calloc((size_t) len + 1, elsz);
    return o;
}

static struct obj *
mkbytes(const char *s)
{
    struct obj *o = mk(O_BYTES, (int) strlen(s), 1);

    memcpy(o->data, s, strlen(s));
    return o;
}

static char *
cstr(jobject b)
{
    struct obj *o = (struct obj *) b;
    char *s;

    if (!o)
        return strdup("");
    s = malloc((size_t) o->len + 1);
    memcpy(s, o->data, (size_t) o->len);
    s[o->len] = '\0';
    return s;
}

static int
next_key(void)
{
    if (!script[script_pos])
        return -1;
    return (unsigned char) script[script_pos++];
}

/* ---- JNI functions --------------------------------------------------- */

static jclass JNICALL f_GetObjectClass(JNIEnv *e, jobject o) { (void) e; (void) o; return (jclass) &ui_class; }
static jclass JNICALL f_FindClass(JNIEnv *e, const char *n) { (void) e; (void) n; return (jclass) &bytearr_class; }
static jobject JNICALL f_NewGlobalRef(JNIEnv *e, jobject o) { (void) e; return o; }
static void JNICALL f_DeleteLocalRef(JNIEnv *e, jobject o) { (void) e; (void) o; /* leaked on purpose: short run */ }
static jboolean JNICALL f_ExceptionCheck(JNIEnv *e) { (void) e; return JNI_FALSE; }
static void JNICALL f_ExceptionDescribe(JNIEnv *e) { (void) e; }
static void JNICALL f_ExceptionClear(JNIEnv *e) { (void) e; }

static jmethodID JNICALL
f_GetMethodID(JNIEnv *e, jclass c, const char *name, const char *sig)
{
    (void) e; (void) c; (void) sig;
    return (jmethodID) strdup(name);
}

static jbyteArray JNICALL f_NewByteArray(JNIEnv *e, jsize n) { (void) e; return (jbyteArray) mk(O_BYTES, n, 1); }
static jintArray JNICALL f_NewIntArray(JNIEnv *e, jsize n) { (void) e; return (jintArray) mk(O_INTS, n, sizeof(jint)); }

static void JNICALL
f_SetByteArrayRegion(JNIEnv *e, jbyteArray a, jsize st, jsize n, const jbyte *b)
{
    (void) e;
    memcpy((char *) ((struct obj *) a)->data + st, b, (size_t) n);
}

static void JNICALL
f_GetByteArrayRegion(JNIEnv *e, jbyteArray a, jsize st, jsize n, jbyte *b)
{
    (void) e;
    memcpy(b, (char *) ((struct obj *) a)->data + st, (size_t) n);
}

static void JNICALL
f_SetIntArrayRegion(JNIEnv *e, jintArray a, jsize st, jsize n, const jint *b)
{
    (void) e;
    memcpy((jint *) ((struct obj *) a)->data + st, b, (size_t) n * sizeof(jint));
}

static void JNICALL
f_GetIntArrayRegion(JNIEnv *e, jintArray a, jsize st, jsize n, jint *b)
{
    (void) e;
    memcpy(b, (jint *) ((struct obj *) a)->data + st, (size_t) n * sizeof(jint));
}

static jsize JNICALL f_GetArrayLength(JNIEnv *e, jarray a) { (void) e; return ((struct obj *) a)->len; }

static jobjectArray JNICALL
f_NewObjectArray(JNIEnv *e, jsize n, jclass c, jobject init)
{
    (void) e; (void) c; (void) init;
    return (jobjectArray) mk(O_OBJARR, n, sizeof(struct obj *));
}

static void JNICALL
f_SetObjectArrayElement(JNIEnv *e, jobjectArray a, jsize i, jobject v)
{
    (void) e;
    ((struct obj **) ((struct obj *) a)->data)[i] = (struct obj *) v;
}

static jobject JNICALL
f_GetObjectArrayElement(JNIEnv *e, jobjectArray a, jsize i)
{
    (void) e;
    return (jobject) ((struct obj **) ((struct obj *) a)->data)[i];
}

static const char *JNICALL
f_GetStringUTFChars(JNIEnv *e, jstring s, jboolean *copy)
{
    (void) e;
    if (copy)
        *copy = JNI_FALSE;
    return (const char *) ((struct obj *) s)->data;
}

static void JNICALL f_ReleaseStringUTFChars(JNIEnv *e, jstring s, const char *c) { (void) e; (void) s; (void) c; }

static jstring JNICALL
f_NewStringUTF(JNIEnv *e, const char *s)
{
    struct obj *o = mkbytes(s);

    (void) e;
    o->t = O_STRING;
    return (jstring) o;
}

static void
dump_map(void)
{
    int x, y;

    if (!lastmap)
        return;
    for (y = 0; y < rows; y++) {
        char line[1024];
        int n = 0, any = 0;

        for (x = 0; x < cols && n < 1000; x++) {
            int cp = lastmap[y * cols + x] & 0x1FFFFF;

            if (cp < 32 || cp > 126)
                cp = cp > 126 ? '?' : ' ';
            if (cp != ' ')
                any = 1;
            line[n++] = (char) cp;
        }
        while (n > 0 && line[n - 1] == ' ')
            n--;
        line[n] = '\0';
        if (any)
            printf("MAP: %s\n", line);
    }
}

static void
call_void(const char *m, va_list ap)
{
    if (!strcmp(m, "onMap")) {
        struct obj *a = va_arg(ap, struct obj *);

        cols = va_arg(ap, int);
        rows = va_arg(ap, int);
        free(lastmap);
        lastmap = malloc((size_t) a->len * sizeof(int));
        memcpy(lastmap, a->data, (size_t) a->len * sizeof(int));
    } else if (!strcmp(m, "onMessage")) {
        char *s = cstr(va_arg(ap, jobject));

        printf("MSG: %s\n", s);
        free(s);
    } else if (!strcmp(m, "onStatus")) {
        struct obj *a = va_arg(ap, struct obj *);
        int i, hp;

        printf("STATUS:");
        for (i = 0; i < a->len; i++) {
            char *s = cstr((jobject) ((struct obj **) a->data)[i]);

            printf(" %s |", s);
            free(s);
        }
        hp = va_arg(ap, int);
        printf(" hp%%=%d\n", hp);
    } else if (!strcmp(m, "showText")) {
        char *t = cstr(va_arg(ap, jobject));
        struct obj *a = va_arg(ap, struct obj *);
        int i;

        printf("TEXT: %s (%d lines)\n", t, a->len);
        for (i = 0; i < a->len; i++) {
            char *s = cstr((jobject) ((struct obj **) a->data)[i]);

            printf("TEXTLINE: %s\n", s);
            free(s);
        }
        free(t);
    } else if (!strcmp(m, "rawPrint")) {
        char *s = cstr(va_arg(ap, jobject));

        printf("RAW: %s\n", s);
        free(s);
    } else if (!strcmp(m, "onPlayer")) {
        char *s = cstr(va_arg(ap, jobject));

        printf("PLAYER: %s\n", s);
        free(s);
    }
    fflush(stdout);
}

static void JNICALL
f_CallVoidMethod(JNIEnv *e, jobject o, jmethodID mid, ...)
{
    va_list ap;

    (void) e; (void) o;
    va_start(ap, mid);
    call_void((const char *) mid, ap);
    va_end(ap);
}

static jint JNICALL
f_CallIntMethod(JNIEnv *e, jobject o, jmethodID mid, ...)
{
    const char *m = (const char *) mid;
    va_list ap;
    jint r = 0;

    (void) e; (void) o;
    va_start(ap, mid);
    if (!strcmp(m, "waitKey")) {
        int mode = va_arg(ap, int);

        if ((mode & 0x0F) == 2) {
            r = (++more_count > 500) ? 0x10001 : ' ';
        } else {
            if (mode & 0x10) {
                command_waits++;
                dump_map();
                if (!script[script_pos]) {
                    printf("KEY: SAVE\n");
                    fflush(stdout);
                    va_end(ap);
                    return 0x10000;
                }
            }
            r = next_key();
            if (r < 0)
                r = 0x10001;
            else
                printf("KEY: '%c' mode=%d\n", r, mode);
        }
    } else if (!strcmp(m, "yesNo")) {
        char *q = cstr(va_arg(ap, jobject));
        char *c = cstr(va_arg(ap, jobject));
        int def = va_arg(ap, int);
        const char *br = strrchr(q, '[');

        if (!*c && br && strchr(br, 'y'))
            r = 'y';
        else if (!*c)
            r = (next_key() < 0) ? 27 : (unsigned char) script[script_pos - 1];
        else if (strchr(c, 'y'))
            r = 'y';
        else
            r = def ? def : 27;
        printf("YN: %s [%s] -> %c\n", q, c, r >= 32 && r < 127 ? r : '?');
        free(q), free(c);
    }
    fflush(stdout);
    va_end(ap);
    return r;
}

static jobject JNICALL
f_CallObjectMethod(JNIEnv *e, jobject o, jmethodID mid, ...)
{
    const char *m = (const char *) mid;
    va_list ap;
    jobject r = 0;

    (void) e; (void) o;
    va_start(ap, mid);
    if (!strcmp(m, "getLine")) {
        char *p = cstr(va_arg(ap, jobject));

        printf("LINE: %s\n", p);
        if (*p && !command_waits)
            r = (jobject) mkbytes(hero);
        free(p);
    } else if (!strcmp(m, "selectMenu")) {
        char *p = cstr(va_arg(ap, jobject));
        int how = va_arg(ap, int);
        struct obj *t = va_arg(ap, struct obj *);
        struct obj *acc = va_arg(ap, struct obj *);
        struct obj *fl = va_arg(ap, struct obj *);
        int i, pick = -1, n_idx = -1;

        printf("MENU: how=%d prompt=%s items=%d\n", how, p, t->len);
        for (i = 0; i < t->len; i++) {
            char *s = cstr((jobject) ((struct obj **) t->data)[i]);
            int a = ((int *) acc->data)[i];

            printf("ITEM: %c - %s\n", a ? a : ' ', s);
            free(s);
            if (pick < 0 && (((int *) fl->data)[i] & 1))
                pick = i;
            if (a == 'n')
                n_idx = i;
        }
        if (how == 1) {
            /* decline the tutorial (no saving inside it) */
            if (strstr(p, "\xd8\xa2\xd9\x85\xd9\x88\xd8\xb2\xd8\xb4") && n_idx >= 0)
                pick = n_idx;
            if (pick >= 0) {
                struct obj *res = mk(O_INTS, 1, sizeof(jint));

                ((jint *) res->data)[0] = pick;
                r = (jobject) res;
            }
        } else {
            r = (jobject) mk(O_INTS, 0, sizeof(jint));
        }
        free(p);
    }
    fflush(stdout);
    va_end(ap);
    return r;
}

int
main(int argc, char **argv)
{
    static Iface fns;
    const Iface *fp = &fns;
    JNIEnv *env = (JNIEnv *) &fp;
    jint (*run)(JNIEnv *, jclass, jstring, jobject, jobjectArray);
    jstring (*version)(JNIEnv *, jclass);
    void *h;
    struct obj *args;
    jint st;

    if (argc < 5) {
        fprintf(stderr, "usage: %s lib dataDir new|restore name [keys]\n", argv[0]);
        return 2;
    }
    hero = argv[4];
    script = argc > 5 ? argv[5] : "";

    fns.GetObjectClass = f_GetObjectClass;
    fns.FindClass = f_FindClass;
    fns.NewGlobalRef = f_NewGlobalRef;
    fns.DeleteLocalRef = f_DeleteLocalRef;
    fns.ExceptionCheck = f_ExceptionCheck;
    fns.ExceptionDescribe = f_ExceptionDescribe;
    fns.ExceptionClear = f_ExceptionClear;
    fns.GetMethodID = f_GetMethodID;
    fns.NewByteArray = f_NewByteArray;
    fns.NewIntArray = f_NewIntArray;
    fns.SetByteArrayRegion = f_SetByteArrayRegion;
    fns.GetByteArrayRegion = f_GetByteArrayRegion;
    fns.SetIntArrayRegion = f_SetIntArrayRegion;
    fns.GetIntArrayRegion = f_GetIntArrayRegion;
    fns.GetArrayLength = f_GetArrayLength;
    fns.NewObjectArray = f_NewObjectArray;
    fns.SetObjectArrayElement = f_SetObjectArrayElement;
    fns.GetObjectArrayElement = f_GetObjectArrayElement;
    fns.GetStringUTFChars = f_GetStringUTFChars;
    fns.ReleaseStringUTFChars = f_ReleaseStringUTFChars;
    fns.NewStringUTF = f_NewStringUTF;
    fns.CallVoidMethod = f_CallVoidMethod;
    fns.CallIntMethod = f_CallIntMethod;
    fns.CallObjectMethod = f_CallObjectMethod;

    h = dlopen(argv[1], RTLD_NOW);
    if (!h) {
        printf("DLOPEN-FAILED: %s\n", dlerror());
        return 3;
    }
    run = (jint (*)(JNIEnv *, jclass, jstring, jobject, jobjectArray)) dlsym(h, "Java_ir_ahuracode_nethackfa_core_NetHackNative_run");
    version = (jstring (*)(JNIEnv *, jclass)) dlsym(h, "Java_ir_ahuracode_nethackfa_core_NetHackNative_version");
    if (!run || !version) {
        printf("DLSYM-FAILED\n");
        return 4;
    }
    printf("VERSION: %s\n", (char *) ((struct obj *) version(env, 0))->data);
    if (!strcmp(argv[3], "restore")) {
        args = mk(O_OBJARR, 2, sizeof(struct obj *));
        ((struct obj **) args->data)[0] = (struct obj *) f_NewStringUTF(env, "-u");
        ((struct obj **) args->data)[1] = (struct obj *) f_NewStringUTF(env, hero);
    } else {
        args = mk(O_OBJARR, 0, sizeof(struct obj *));
    }
    st = run(env, 0, f_NewStringUTF(env, argv[2]), (jobject) &ui_obj, (jobjectArray) args);
    printf("EXIT: %d commandWaits=%d\n", (int) st, command_waits);
    return 0;
}
