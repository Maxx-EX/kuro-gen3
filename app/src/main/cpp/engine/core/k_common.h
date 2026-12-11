/* ============================================================================
 * KURO Engine Gen3 — 公共基础头文件
 * 纯 C11，无 C++，无第三方依赖。
 * ==========================================================================*/
#ifndef KURO_COMMON_H
#define KURO_COMMON_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#define KURO_MAX(a, b)      ((a) > (b) ? (a) : (b))
#define KURO_MIN(a, b)      ((a) < (b) ? (a) : (b))
#define KURO_CLAMP(x, a, b) KURO_MIN(KURO_MAX((x), (a)), (b))
#define KURO_COUNT(a)       ((int)(sizeof(a) / sizeof((a)[0])))
#define KURO_PI             3.14159265358979323846f
#define KURO_TAU            6.28318530717958647692f
#define KURO_DEG2RAD(d)     ((d) * (KURO_PI / 180.0f))

typedef struct { float x, y; } kvec2;
typedef struct { float x, y, w, h; } krect;
typedef struct { float r, g, b, a; } kcolor;

#endif /* KURO_COMMON_H */