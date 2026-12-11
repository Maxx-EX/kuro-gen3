/* KURO Engine Gen3 — 日志 */
#ifndef KURO_LOG_H
#define KURO_LOG_H

#include <android/log.h>

void k_log_impl(int prio, const char* fmt, ...);

#define KLOGI(...) k_log_impl(ANDROID_LOG_INFO, __VA_ARGS__)
#define KLOGW(...) k_log_impl(ANDROID_LOG_WARN, __VA_ARGS__)
#define KLOGE(...) k_log_impl(ANDROID_LOG_ERROR, __VA_ARGS__)

#endif