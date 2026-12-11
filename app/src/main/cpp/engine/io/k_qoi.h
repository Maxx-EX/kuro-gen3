/* KURO Engine Gen3 — QOI 图像解码器（https://qoiformat.org）
 *
 * 引擎不依赖 libpng / zlib：资源流水线（tools/pack_assets.py）把像素图
 * 编码为 QOI，运行时用下面这 70 行代码解成 RGBA8888 再上传 GPU。
 */
#ifndef KURO_QOI_H
#define KURO_QOI_H

#include "k_common.h"

/* 返回 malloc 的 RGBA8888 缓冲区，调用方负责 free。失败返回 NULL。 */
unsigned char* k_qoi_decode(const unsigned char* data, size_t size, int* out_w, int* out_h);

#endif