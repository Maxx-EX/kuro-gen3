#include "k_asset.h"
#include "k_qoi.h"
#include "k_log.h"

static AAssetManager* g_mgr = NULL;

void k_asset_set_manager(AAssetManager* mgr) { g_mgr = mgr; }

unsigned char* k_asset_read(const char* path, int* out_size) {
    if (!g_mgr || !path) return NULL;
    AAsset* a = AAssetManager_open(g_mgr, path, AASSET_MODE_BUFFER);
    if (!a) {
        KLOGW("asset 打开失败: %s", path);
        return NULL;
    }
    off_t len = AAsset_getLength(a);
    if (len <= 0 || len > 32 * 1024 * 1024) {
        AAsset_close(a);
        return NULL;
    }
    unsigned char* buf = (unsigned char*)malloc((size_t)len + 1);
    if (!buf) { AAsset_close(a); return NULL; }
    int read = (int)AAsset_read(a, buf, (size_t)len);
    AAsset_close(a);
    if (read < 0) { free(buf); return NULL; }
    buf[read] = 0;
    if (out_size) *out_size = read;
    return buf;
}

bool k_asset_load_qoi(const char* path, unsigned char** out_rgba, int* out_w, int* out_h) {
    int size = 0;
    unsigned char* raw = k_asset_read(path, &size);
    if (!raw) return false;
    unsigned char* rgba = k_qoi_decode(raw, (size_t)size, out_w, out_h);
    free(raw);
    if (!rgba) {
        KLOGE("qoi 解码失败: %s", path);
        return false;
    }
    *out_rgba = rgba;
    return true;
}