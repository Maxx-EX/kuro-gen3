#include "k_log.h"
#include <stdarg.h>
#include <stdio.h>

void k_log_impl(int prio, const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    __android_log_write(prio, "KURO", buf);
}