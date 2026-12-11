#include "k_audio.h"
#include "k_log.h"
#include "k_math.h"
#include <aaudio/AAudio.h>

#define KVOICES 16
#define TRIG_CAP 64

typedef struct {
    bool active;
    int type;
    float phase;      /* 0..1 */
    float freq;       /* 当前频率 */
    float freq_end;
    float amp;
    float decay;      /* 每秒衰减系数 */
    float vol;
    float lp;         /* 简单一阶低通状态 */
    uint32_t noise;
} kvoice;

static kvoice g_voices[KVOICES];
static AAudioStream* g_stream = NULL;
static int g_rate = 48000;
static volatile bool g_enabled = true;
static bool g_tried = false;

static int trig_type[TRIG_CAP];
static float trig_vol[TRIG_CAP];
static float trig_pitch[TRIG_CAP];
static volatile int trig_head = 0, trig_tail = 0;

static inline uint32_t xorshift(uint32_t* s) {
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

static inline float rnd_bipolar(uint32_t* s) {
    return ((float)(xorshift(s) >> 8) / 8388608.0f) - 1.0f;
}

static void configure(kvoice* v, int type, float vol, float pitch) {
    memset(v, 0, sizeof(*v));
    v->active = true;
    v->type = type;
    v->vol = vol;
    v->noise = 0x1234567u + (uint32_t)(type * 7919);

    switch (type) {
        case KSND_SLASH:  v->freq = 2600.f * pitch; v->freq_end = 700.f;  v->decay = 26.f; break;
        case KSND_HIT:    v->freq = 240.f * pitch;  v->freq_end = 70.f;   v->decay = 16.f; break;
        case KSND_DASH:   v->freq = 320.f * pitch;  v->freq_end = 1400.f; v->decay = 12.f; break;
        case KSND_HURT:   v->freq = 190.f * pitch;  v->freq_end = 60.f;   v->decay = 6.5f; break;
        case KSND_DEATH:  v->freq = 120.f * pitch;  v->freq_end = 32.f;   v->decay = 2.2f; break;
        case KSND_UI:     v->freq = 1180.f * pitch; v->freq_end = 1180.f; v->decay = 30.f; break;
        case KSND_SPAWN:  v->freq = 90.f * pitch;   v->freq_end = 460.f;  v->decay = 9.f;  break;
        case KSND_WAVE:   v->freq = 420.f * pitch;  v->freq_end = 880.f;  v->decay = 5.f;  break;
        default:          v->freq = 440.f; v->freq_end = 440.f; v->decay = 20.f; break;
    }
    v->amp = 0.0f;
}

static float voice_render(kvoice* v, float dt_ratio) {
    if (!v->active) return 0.0f;

    v->freq += (v->freq_end - v->freq) * 0.0025f * dt_ratio;
    v->phase += v->freq / (float)g_rate * dt_ratio;
    if (v->phase >= 1.0f) v->phase -= 1.0f;

    float s = 0.0f;
    float ph = v->phase;
    switch (v->type) {
        case KSND_SLASH: {
            float n = rnd_bipolar(&v->noise);
            v->lp += (n - v->lp) * 0.55f;
            s = v->lp * 0.9f + sinf(ph * KURO_TAU) * 0.25f;
            break;
        }
        case KSND_HIT: {
            float sq = (ph < 0.5f) ? 1.0f : -1.0f;
            float n = rnd_bipolar(&v->noise) * 0.45f;
            s = sq * 0.55f + n;
            break;
        }
        case KSND_DASH: {
            s = sinf(ph * KURO_TAU) * 0.6f + rnd_bipolar(&v->noise) * 0.18f;
            break;
        }
        case KSND_HURT: {
            float saw = ph * 2.0f - 1.0f;
            s = saw * 0.5f + rnd_bipolar(&v->noise) * 0.25f;
            break;
        }
        case KSND_DEATH: {
            float saw = ph * 2.0f - 1.0f;
            s = saw * 0.35f + sinf(ph * KURO_TAU) * 0.3f + rnd_bipolar(&v->noise) * 0.2f;
            break;
        }
        case KSND_SPAWN: {
            float n = rnd_bipolar(&v->noise);
            v->lp += (n - v->lp) * 0.2f;
            s = v->lp * 0.8f + sinf(ph * KURO_TAU) * 0.2f;
            break;
        }
        case KSND_WAVE: {
            s = sinf(ph * KURO_TAU) * 0.5f + sinf(ph * KURO_TAU * 2.0f) * 0.15f;
            break;
        }
        case KSND_UI: {
            s = (ph < 0.5f ? 0.55f : -0.55f);
            break;
        }
        default: {
            s = sinf(ph * KURO_TAU) * 0.4f;
            break;
        }
    }

    v->amp += (1.0f - v->amp) * 0.02f * dt_ratio;
    float env = v->amp * expf(-v->decay * 0.02f * dt_ratio);
    v->vol *= expf(-v->decay * 0.02f * dt_ratio);
    if (v->vol < 0.0015f) v->active = false;
    return s * env * v->vol;
}

static aaudio_data_callback_result_t on_data(AAudioStream* stream, void* user,
                                             void* audio, int32_t frames) {
    (void)stream; (void)user;
    int16_t* out = (int16_t*)audio;
    if (!g_enabled) {
        memset(out, 0, (size_t)frames * 2 * sizeof(int16_t));
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }

    /* 拉取触发事件 */
    while (trig_tail != trig_head) {
        int i = trig_tail % TRIG_CAP;
        for (int v = 0; v < KVOICES; v++) {
            if (!g_voices[v].active) {
                configure(&g_voices[v], trig_type[i], trig_vol[i], trig_pitch[i]);
                break;
            }
        }
        trig_tail = (trig_tail + 1) % TRIG_CAP;
    }

    float dt_ratio = (float)g_rate / 48000.0f;

    for (int32_t f = 0; f < frames; f++) {
        float mix = 0.0f;
        for (int v = 0; v < KVOICES; v++) {
            if (g_voices[v].active) mix += voice_render(&g_voices[v], dt_ratio);
        }
        if (mix > 1.0f) mix = 1.0f;
        if (mix < -1.0f) mix = -1.0f;
        int16_t s = (int16_t)(mix * 22000.0f);
        out[f * 2 + 0] = s;
        out[f * 2 + 1] = s;
    }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

void k_audio_init(void) {
    if (g_tried) return;
    g_tried = true;
    memset(g_voices, 0, sizeof(g_voices));

    AAudioStreamBuilder* b = NULL;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK || !b) {
        KLOGW("AAudio 不可用，静音运行");
        return;
    }
    AAudioStreamBuilder_setDirection(b, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setChannelCount(b, 2);
    AAudioStreamBuilder_setSampleRate(b, 48000);
    AAudioStreamBuilder_setDataCallback(b, on_data, NULL);

    aaudio_result_t r = AAudioStreamBuilder_openStream(b, &g_stream);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK || !g_stream) {
        KLOGW("AAudio 打开失败 (%d)", (int)r);
        g_stream = NULL;
        return;
    }
    int rate = AAudioStream_getSampleRate(g_stream);
    if (rate > 8000) g_rate = rate;
    if (AAudioStream_requestStart(g_stream) != AAUDIO_OK) {
        KLOGW("AAudio 启动失败");
        AAudioStream_close(g_stream);
        g_stream = NULL;
        return;
    }
    KLOGI("AAudio 就绪 %d Hz", g_rate);
}

void k_audio_shutdown(void) {
    if (!g_stream) return;
    AAudioStream_requestStop(g_stream);
    AAudioStream_close(g_stream);
    g_stream = NULL;
}

void k_audio_set_enabled(bool on) { g_enabled = on; }
bool k_audio_enabled(void) { return g_enabled; }

void k_audio_play(ksnd id, float volume, float pitch) {
    if (!g_enabled || !g_stream) return;
    int next = (trig_head + 1) % TRIG_CAP;
    if (next == trig_tail) return;
    int i = trig_head % TRIG_CAP;
    trig_type[i] = (int)id;
    trig_vol[i] = k_saturate(volume);
    trig_pitch[i] = pitch <= 0.01f ? 1.0f : pitch;
    __atomic_store_n(&trig_head, next, __ATOMIC_RELEASE);
}