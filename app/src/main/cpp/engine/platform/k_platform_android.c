#include <jni.h>
#include <pthread.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>

#include <android/asset_manager_jni.h>
#include <android/native_window_jni.h>

#include "k_platform.h"
#include "core/k_log.h"
#include "io/k_asset.h"
#include "platform/k_audio.h"
#include "platform/k_input.h"
#include "render/k_gfx.h"
#include "k_engine.h"

/* ------------------------------------------------------------------ */
/* 全局状态                                                           */
/* ------------------------------------------------------------------ */
static JavaVM* g_vm = NULL;
static jobject g_host = NULL;             /* MainActivity / GameActivity 全局引用 */
static jmethodID g_m_haptic = NULL;
static jmethodID g_m_config = NULL;

void kuro_boot(void);

static ANativeWindow* g_window = NULL;
static pthread_t g_thread;
static volatile bool g_thread_alive = false;
static volatile bool g_suspended = false;
static volatile bool g_abort = false;
static bool g_sfx_user = true;

/* ------------------------------------------------------------------ */
/* JNI 辅助                                                           */
/* ------------------------------------------------------------------ */
JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void)reserved;
    g_vm = vm;
    return JNI_VERSION_1_6;
}

static JNIEnv* attach_env(bool* did_attach) {
    JNIEnv* env = NULL;
    *did_attach = false;
    if (!g_vm) return NULL;
    jint r = (*g_vm)->GetEnv(g_vm, (void**)&env, JNI_VERSION_1_6);
    if (r == JNI_EDETACHED) {
        if ((*g_vm)->AttachCurrentThread(g_vm, &env, NULL) == JNI_OK) {
            *did_attach = true;
        } else {
            return NULL;
        }
    }
    return env;
}

static void detach_env(bool did_attach) {
    if (did_attach && g_vm) (*g_vm)->DetachCurrentThread(g_vm);
}

void k_platform_notify_config(int quality, bool sfx) {
    if (!g_host || !g_m_config) return;
    bool attached = false;
    JNIEnv* env = attach_env(&attached);
    if (!env) return;
    (*env)->CallVoidMethod(env, g_host, g_m_config, (jint)quality, (jboolean)sfx);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    detach_env(attached);
}

void k_platform_haptic(int millis) {
    if (!g_host || !g_m_haptic) return;
    bool attached = false;
    JNIEnv* env = attach_env(&attached);
    if (!env) return;
    (*env)->CallVoidMethod(env, g_host, g_m_haptic, (jint)millis);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    detach_env(attached);
}

const char* k_platform_abi(void) {
#if defined(__aarch64__)
    return "arm64-v8a";
#elif defined(__arm__)
    return "armeabi-v7a";
#elif defined(__x86_64__)
    return "x86_64";
#elif defined(__i386__)
    return "x86";
#else
    return "unknown";
#endif
}

bool k_platform_suspended(void) { return g_suspended; }

/* ------------------------------------------------------------------ */
/* 渲染线程                                                           */
/* ------------------------------------------------------------------ */
static void* render_thread(void* arg) {
    ANativeWindow* win = (ANativeWindow*)arg;
    KLOGI("渲染线程启动 [%s]", k_platform_abi());

    if (!k_gfx_init(win)) {
        KLOGE("图形设备初始化失败");
        g_thread_alive = false;
        return NULL;
    }
    if (g_abort) {
        k_gfx_shutdown();
        g_thread_alive = false;
        return NULL;
    }
    k_audio_init();
    kuro_boot();
    k_engine_run();
    k_audio_shutdown();
    k_gfx_shutdown();

    KLOGI("渲染线程结束");
    g_thread_alive = false;
    return NULL;
}

/* ------------------------------------------------------------------ */
/* JNI 方法                                                           */
/* ------------------------------------------------------------------ */
#define JNI_FN(name) Java_dev_kuro_gen3_NativeBridge_##name
#define ARGS JNIEnv* env, jobject thiz
#define UNUSED (void)env; (void)thiz;

JNIEXPORT jstring JNICALL JNI_FN(engineVersion)(ARGS) {
    (void)thiz;
    return (*env)->NewStringUTF(env, "GEN3.1.0");
}

JNIEXPORT jstring JNICALL JNI_FN(engineSpec)(ARGS) {
    (void)thiz;
    static const char* spec =
        "CORE      C11 arena / 固定步长 120Hz / 插值渲染\n"
        "RENDER    GLES3 批量精灵 · 480x270 虚拟像素\n"
        "POST      扫描线 / 暗角 / 色散 / 颗粒 / 闪白\n"
        "ASSET     QOI 解码器 + JSON 数据驱动\n"
        "AUDIO     AAudio 实时合成（零音频资源）\n"
        "INPUT     多指事件队列（跨线程安全）\n"
        "FEEL      命中停顿 / 屏幕震动 / 连击 / 粒子\n"
        "BUILD     CMake + AGP + NDK 交叉编译";
    return (*env)->NewStringUTF(env, spec);
}

JNIEXPORT jstring JNICALL JNI_FN(deviceInfo)(ARGS) {
    (void)thiz;
    char buf[512];
    if (!k_gfx_probe(buf, (int)sizeof(buf))) {
        snprintf(buf, sizeof(buf), "GLES 探测失败（设备可能不支持 ES3）");
    }
    char out[640];
    snprintf(out, sizeof(out), "%s\nABI   %s", buf, k_platform_abi());
    return (*env)->NewStringUTF(env, out);
}

JNIEXPORT void JNICALL JNI_FN(setAssetManager)(ARGS, jobject mgr) {
    (void)env; (void)thiz;
    AAssetManager* am = AAssetManager_fromJava(env, mgr);
    k_asset_set_manager(am);
    KLOGI("AssetManager 已绑定");
}

JNIEXPORT void JNICALL JNI_FN(setHost)(ARGS, jobject host) {
    (void)thiz;
    if (g_host) { (*env)->DeleteGlobalRef(env, g_host); g_host = NULL; }
    if (host) {
        g_host = (*env)->NewGlobalRef(env, host);
        jclass cls = (*env)->GetObjectClass(env, host);
        g_m_haptic = (*env)->GetMethodID(env, cls, "onEngineHaptic", "(I)V");
        if (!g_m_haptic) {
            (*env)->ExceptionClear(env);
            KLOGW("未找到 onEngineHaptic(int)");
        }
        g_m_config = (*env)->GetMethodID(env, cls, "onEngineConfig", "(IZ)V");
        if (!g_m_config) (*env)->ExceptionClear(env);
        (*env)->DeleteLocalRef(env, cls);
    }
}

JNIEXPORT jboolean JNICALL JNI_FN(attachWindow)(ARGS, jobject surface) {
    (void)thiz;
    if (!surface) return JNI_FALSE;

    if (g_thread_alive) {
        /* 已经有一个渲染线程在跑：只换窗口不做重建 */
        return JNI_TRUE;
    }

    ANativeWindow* win = ANativeWindow_fromSurface(env, surface);
    if (!win) { KLOGE("ANativeWindow_fromSurface 失败"); return JNI_FALSE; }

    if (g_window) ANativeWindow_release(g_window);
    g_window = win;
    g_suspended = false;
    g_abort = false;
    k_engine_start();

    if (pthread_create(&g_thread, NULL, render_thread, win) != 0) {
        KLOGE("渲染线程创建失败");
        ANativeWindow_release(g_window);
        g_window = NULL;
        return JNI_FALSE;
    }
    g_thread_alive = true;
    return JNI_TRUE;
}

JNIEXPORT void JNICALL JNI_FN(resizeWindow)(ARGS, jint w, jint h) {
    (void)env; (void)thiz;
    k_gfx_resize((int)w, (int)h);
    k_input_set_viewport((int)w, (int)h, KURO_VIRTUAL_W, KURO_VIRTUAL_H);
}

JNIEXPORT void JNICALL JNI_FN(detachWindow)(ARGS) {
    (void)env; (void)thiz;
    if (g_thread_alive) {
        g_abort = true;
        k_engine_stop();
        pthread_join(g_thread, NULL);
        g_thread_alive = false;
    }
    if (g_window) {
        ANativeWindow_release(g_window);
        g_window = NULL;
    }
}

JNIEXPORT void JNICALL JNI_FN(pause)(ARGS) {
    (void)env; (void)thiz;
    g_suspended = true;
    k_engine_set_paused(true);
    k_audio_set_enabled(false);
}

JNIEXPORT void JNICALL JNI_FN(resume)(ARGS) {
    (void)env; (void)thiz;
    g_suspended = false;
    k_engine_set_paused(false);
    k_audio_set_enabled(g_sfx_user);
}

JNIEXPORT void JNICALL JNI_FN(back)(ARGS) {
    (void)env; (void)thiz;
    k_input_back_event();
}

JNIEXPORT void JNICALL JNI_FN(touch)(ARGS, jint action, jint id, jfloat x, jfloat y) {
    (void)env; (void)thiz;
    static int dbg = 0;
    if (dbg < 8) {
        dbg++;
        KLOGI("touch a=%d id=%d raw=(%.1f,%.1f) surface=%dx%d",
              (int)action, (int)id, x, y, k_gfx_surface_w(), k_gfx_surface_h());
    }
    k_input_queue_event((int)action, (int)id, (float)x, (float)y);
}

JNIEXPORT void JNICALL JNI_FN(setAutostart)(ARGS, jboolean on) {
    (void)env; (void)thiz;
    k_engine_set_autostart(on == JNI_TRUE);
}

/* Kotlin 侧调用大模型生成关卡后，把校验过的 JSON 交给引擎 */
JNIEXPORT void JNICALL JNI_FN(setAiWorld)(ARGS, jstring json) {
    (void)thiz;
    if (!json) { k_engine_set_ai_world(NULL, 0); return; }
    const char* s = (*env)->GetStringUTFChars(env, json, NULL);
    if (!s) return;
    k_engine_set_ai_world(s, (int)strlen(s));
    (*env)->ReleaseStringUTFChars(env, json, s);
}

JNIEXPORT void JNICALL JNI_FN(setConfig)(ARGS, jint quality, jboolean sfx) {
    (void)env; (void)thiz;
    k_engine_set_quality((int)quality);
    g_sfx_user = (sfx == JNI_TRUE);
    k_audio_set_enabled(g_sfx_user);
}

JNIEXPORT jboolean JNICALL JNI_FN(isRunning)(ARGS) {
    (void)env; (void)thiz;
    return g_thread_alive ? JNI_TRUE : JNI_FALSE;
}