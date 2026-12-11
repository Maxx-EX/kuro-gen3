/* KURO Engine Gen3 — 资源读取（APK assets） */
#ifndef KURO_ASSET_H
#define KURO_ASSET_H

#include "k_common.h"
#include <android/asset_manager.h>

void  k_asset_set_manager(AAssetManager* mgr);
/* 返回 malloc 缓冲区（末尾保证有 1 字节 0，便于当文本用），失败 NULL */
unsigned char* k_asset_read(const char* path, int* out_size);
/* 便捷：直接解码 .qoi 资源 */
bool k_asset_load_qoi(const char* path, unsigned char** out_rgba, int* out_w, int* out_h);

#endif