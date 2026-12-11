/* KURO Engine Gen3 — 音频（AAudio 实时合成，无音频资源文件）
 *
 * 引擎内置一个极小的减法合成器：每个音效由一条"振荡器 + 包络"描述，
 * 运行时直接在 AAudio 回调里合成，所以 APK 里没有任何 wav/ogg。
 */
#ifndef KURO_AUDIO_H
#define KURO_AUDIO_H

#include "k_common.h"

typedef enum {
    KSND_SLASH = 0,
    KSND_HIT,
    KSND_DASH,
    KSND_HURT,
    KSND_DEATH,
    KSND_UI,
    KSND_SPAWN,
    KSND_WAVE,
    KSND_COUNT
} ksnd;

void k_audio_init(void);
void k_audio_shutdown(void);
void k_audio_set_enabled(bool on);
bool k_audio_enabled(void);
void k_audio_play(ksnd id, float volume, float pitch);

#endif