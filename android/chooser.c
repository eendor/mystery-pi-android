// Game chooser for APKs that bundle several games (the Mystery P.I. set).
// Shows a picture prepared at packaging time (assets/chooser.rgba: width,
// height, then RGBA pixels) with one cover per game, and on a tap starts the
// activity alias for that game, whose meta-data names its own library.
//
// assets/chooser.txt lists one line per game: "<x0> <y0> <x1> <y1> <alias>",
// the cover's rectangle in picture pixels and the alias's class name.
#include <android/asset_manager.h>
#include <android/input.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <jni.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "chooser", __VA_ARGS__)
#define MAX_GAMES 8

static ANativeActivity *g_activity;
static uint32_t *g_picture;
static uint32_t g_pw, g_ph;
static struct { int32_t x0, y0, x1, y1; char alias[128]; } g_games[MAX_GAMES];
static int g_game_count;
static ANativeWindow *g_window;
static AInputQueue *g_queue;
static int32_t g_view_x, g_view_y, g_view_w, g_view_h;
static int32_t g_down_x, g_down_y;
static bool g_launched;

static void *read_asset(const char *name, size_t *size) {
    AAsset *a = AAssetManager_open(g_activity->assetManager, name, AASSET_MODE_BUFFER);
    if (!a) return NULL;
    size_t n = (size_t)AAsset_getLength(a);
    void *data = malloc(n + 1);
    if (data && AAsset_read(a, data, n) != (int)n) { free(data); data = NULL; }
    if (data) ((char *)data)[n] = 0;
    AAsset_close(a);
    *size = n;
    return data;
}

static void load(void) {
    size_t size;
    uint32_t *raw = read_asset("chooser.rgba", &size);
    if (raw && size >= 8 && (size_t)raw[0] * raw[1] * 4 + 8 == size) {
        g_pw = raw[0];
        g_ph = raw[1];
        g_picture = raw + 2;
    }
    char *text = read_asset("chooser.txt", &size);
    for (char *line = text ? strtok(text, "\r\n") : NULL; line && g_game_count < MAX_GAMES;
         line = strtok(NULL, "\r\n")) {
        if (sscanf(line, "%d %d %d %d %127s", &g_games[g_game_count].x0, &g_games[g_game_count].y0,
                   &g_games[g_game_count].x1, &g_games[g_game_count].y1,
                   g_games[g_game_count].alias) == 5)
            ++g_game_count;
    }
    free(text);
}

// The picture, scaled to fit and centred, on black.
static void draw(void) {
    if (!g_window || !g_picture) return;
    int32_t ww = ANativeWindow_getWidth(g_window), wh = ANativeWindow_getHeight(g_window);
    if (ww <= 0 || wh <= 0) return;
    ANativeWindow_setBuffersGeometry(g_window, ww, wh, AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM);
    ANativeWindow_Buffer buffer;
    if (ANativeWindow_lock(g_window, &buffer, NULL) != 0) return;
    // Stretched to fill the screen, like the games.
    int64_t w = ww, h = wh;
    g_view_w = (int32_t)w;
    g_view_h = (int32_t)h;
    g_view_x = (ww - g_view_w) / 2;
    g_view_y = (wh - g_view_h) / 2;
    uint32_t *out = buffer.bits;
    for (int32_t y = 0; y < buffer.height; ++y) {
        uint32_t *row = out + (size_t)y * buffer.stride;
        int32_t py = y - g_view_y;
        if (py < 0 || py >= g_view_h) { memset(row, 0, (size_t)buffer.width * 4); continue; }
        // Bilinear sampling of the picture, in 24.8 fixed point.
        int64_t sy = (((int64_t)py * 2 + 1) * g_ph * 128) / g_view_h - 128;
        if (sy < 0) sy = 0;
        uint32_t y0 = (uint32_t)(sy >> 8), y1 = y0 + 1 < g_ph ? y0 + 1 : y0;
        uint32_t fy = (uint32_t)(sy & 255);
        const uint32_t *r0 = g_picture + (size_t)y0 * g_pw, *r1 = g_picture + (size_t)y1 * g_pw;
        for (int32_t x = 0; x < buffer.width; ++x) {
            int32_t px = x - g_view_x;
            if (px < 0 || px >= g_view_w) { row[x] = 0xFF000000u; continue; }
            int64_t sx = (((int64_t)px * 2 + 1) * g_pw * 128) / g_view_w - 128;
            if (sx < 0) sx = 0;
            uint32_t x0 = (uint32_t)(sx >> 8), x1 = x0 + 1 < g_pw ? x0 + 1 : x0;
            uint32_t fx = (uint32_t)(sx & 255);
            uint32_t a = r0[x0], b = r0[x1], c = r1[x0], d = r1[x1], v = 0;
            for (int s = 0; s < 24; s += 8) {
                uint32_t top = ((a >> s & 255) * (256 - fx) + (b >> s & 255) * fx) >> 8;
                uint32_t bottom = ((c >> s & 255) * (256 - fx) + (d >> s & 255) * fx) >> 8;
                v |= ((top * (256 - fy) + bottom * fy) >> 8) << s;
            }
            row[x] = v | 0xFF000000u;
        }
    }
    ANativeWindow_unlockAndPost(g_window);
}

// Starts the chosen game's alias in this task and closes the chooser.
static void launch(const char *alias) {
    JNIEnv *env = g_activity->env;
    (*env)->PushLocalFrame(env, 16);
    jclass intent_class = (*env)->FindClass(env, "android/content/Intent");
    jobject intent = (*env)->NewObject(env, intent_class,
        (*env)->GetMethodID(env, intent_class, "<init>", "()V"));
    jclass activity_class = (*env)->GetObjectClass(env, g_activity->clazz);
    jstring package = (*env)->CallObjectMethod(env, g_activity->clazz,
        (*env)->GetMethodID(env, activity_class, "getPackageName", "()Ljava/lang/String;"));
    jstring name = (*env)->NewStringUTF(env, alias);
    (*env)->CallObjectMethod(env, intent, (*env)->GetMethodID(env, intent_class, "setClassName",
        "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;"), package, name);
    (*env)->CallVoidMethod(env, g_activity->clazz, (*env)->GetMethodID(env, activity_class,
        "startActivity", "(Landroid/content/Intent;)V"), intent);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionDescribe(env);
        (*env)->ExceptionClear(env);
        LOG("could not start %s", alias);
    } else {
        g_launched = true;
        ANativeActivity_finish(g_activity);
    }
    (*env)->PopLocalFrame(env, NULL);
}

static void tap(int32_t x, int32_t y) {
    if (!g_view_w || !g_view_h || g_launched) return;
    int32_t px = (int32_t)(((int64_t)x - g_view_x) * g_pw / g_view_w);
    int32_t py = (int32_t)(((int64_t)y - g_view_y) * g_ph / g_view_h);
    for (int i = 0; i < g_game_count; ++i)
        if (px >= g_games[i].x0 && px < g_games[i].x1 && py >= g_games[i].y0 && py < g_games[i].y1) {
            LOG("chose %s", g_games[i].alias);
            launch(g_games[i].alias);
            return;
        }
}

static int on_input(int fd, int events, void *data) {
    (void)fd; (void)events; (void)data;
    AInputEvent *event;
    while (g_queue && AInputQueue_getEvent(g_queue, &event) >= 0) {
        if (AInputQueue_preDispatchEvent(g_queue, event)) continue;
        int handled = 0;
        if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION) {
            int action = AMotionEvent_getAction(event) & AMOTION_EVENT_ACTION_MASK;
            int32_t x = (int32_t)AMotionEvent_getX(event, 0), y = (int32_t)AMotionEvent_getY(event, 0);
            if (action == AMOTION_EVENT_ACTION_DOWN) { g_down_x = x; g_down_y = y; }
            else if (action == AMOTION_EVENT_ACTION_UP) tap(g_down_x, g_down_y);
            handled = 1;
        }
        AInputQueue_finishEvent(g_queue, event, handled);
    }
    return 1;
}

static void on_window_created(ANativeActivity *a, ANativeWindow *w) { (void)a; g_window = w; draw(); }
static void on_window_redraw(ANativeActivity *a, ANativeWindow *w) { (void)a; g_window = w; draw(); }
static void on_window_resized(ANativeActivity *a, ANativeWindow *w) { (void)a; g_window = w; draw(); }
static void on_window_destroyed(ANativeActivity *a, ANativeWindow *w) { (void)a; (void)w; g_window = NULL; }
static void on_queue_created(ANativeActivity *a, AInputQueue *q) {
    (void)a;
    g_queue = q;
    AInputQueue_attachLooper(q, ALooper_forThread(), 1, on_input, NULL);
}
static void on_queue_destroyed(ANativeActivity *a, AInputQueue *q) {
    (void)a;
    AInputQueue_detachLooper(q);
    g_queue = NULL;
}

// Hides the status and navigation bars like the games do.
static void immersive(ANativeActivity *a) {
    JNIEnv *env = a->env;
    (*env)->PushLocalFrame(env, 8);
    jclass activity_class = (*env)->GetObjectClass(env, a->clazz);
    jobject window = (*env)->CallObjectMethod(env, a->clazz,
        (*env)->GetMethodID(env, activity_class, "getWindow", "()Landroid/view/Window;"));
    jobject decor = window ? (*env)->CallObjectMethod(env, window, (*env)->GetMethodID(env,
        (*env)->GetObjectClass(env, window), "getDecorView", "()Landroid/view/View;")) : NULL;
    if (decor)
        (*env)->CallVoidMethod(env, decor, (*env)->GetMethodID(env, (*env)->GetObjectClass(env, decor),
            "setSystemUiVisibility", "(I)V"), 0x1706);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
}

static void on_focus(ANativeActivity *a, int focused) { if (focused) immersive(a); }

__attribute__((visibility("default")))
void ANativeActivity_onCreate(ANativeActivity *activity, void *saved, size_t saved_size) {
    (void)saved; (void)saved_size;
    g_activity = activity;
    g_launched = false;
    if (!g_picture) load();
    activity->callbacks->onNativeWindowCreated = on_window_created;
    activity->callbacks->onNativeWindowRedrawNeeded = on_window_redraw;
    activity->callbacks->onNativeWindowResized = on_window_resized;
    activity->callbacks->onNativeWindowDestroyed = on_window_destroyed;
    activity->callbacks->onInputQueueCreated = on_queue_created;
    activity->callbacks->onInputQueueDestroyed = on_queue_destroyed;
    activity->callbacks->onWindowFocusChanged = on_focus;
}
