/* KURO Engine Gen3 — 平台层对外接口（Android 实现） */
#ifndef KURO_PLATFORM_H
#define KURO_PLATFORM_H

#include "k_common.h"

/* 触发手机震动（跨线程安全，内部 attach 到 JVM） */
void k_platform_haptic(int millis);
/* 编译期 ABI 名，例如 arm64-v8a */
const char* k_platform_abi(void);
/* 是否处于后台 */
bool k_platform_suspended(void);
/* 把画质/音效变更回传给 Kotlin 侧持久化 */
void k_platform_notify_config(int quality, bool sfx);

#endif