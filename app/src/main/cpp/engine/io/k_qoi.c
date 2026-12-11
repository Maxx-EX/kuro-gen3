#include "k_qoi.h"

#define QOI_OP_INDEX 0x00
#define QOI_OP_DIFF  0x40
#define QOI_OP_LUMA  0x80
#define QOI_OP_RUN   0xc0
#define QOI_OP_RGB   0xfe
#define QOI_OP_RGBA  0xff
#define QOI_MASK_2   0xc0

typedef struct { unsigned char r, g, b, a; } qpix;

static int qhash(qpix p) { return (p.r * 3 + p.g * 5 + p.b * 7 + p.a * 11) % 64; }

unsigned char* k_qoi_decode(const unsigned char* data, size_t size, int* out_w, int* out_h) {
    if (!data || size < 22) return NULL;
    if (memcmp(data, "qoif", 4) != 0) return NULL;

    uint32_t w = ((uint32_t)data[4] << 24) | ((uint32_t)data[5] << 16) |
                 ((uint32_t)data[6] << 8) | (uint32_t)data[7];
    uint32_t h = ((uint32_t)data[8] << 24) | ((uint32_t)data[9] << 16) |
                 ((uint32_t)data[10] << 8) | (uint32_t)data[11];
    if (w == 0 || h == 0 || w > 8192 || h > 8192) return NULL;
    if ((uint64_t)w * h > 64ull * 1024ull * 1024ull) return NULL;

    unsigned char* out = (unsigned char*)malloc((size_t)w * h * 4);
    if (!out) return NULL;

    qpix index[64];
    memset(index, 0, sizeof(index));
    qpix px = {0, 0, 0, 255};
    int run = 0;
    size_t p = 14;
    size_t chunks_len = size - 8; /* 结尾 8 字节 padding/marker */

    if (chunks_len > size) chunks_len = size;

    for (uint64_t i = 0; i < (uint64_t)w * h; i++) {
        if (run > 0) {
            run--;
        } else if (p < chunks_len) {
            int b1 = data[p++];
            if (b1 == QOI_OP_RGB) {
                px.r = data[p]; px.g = data[p + 1]; px.b = data[p + 2]; p += 3;
            } else if (b1 == QOI_OP_RGBA) {
                px.r = data[p]; px.g = data[p + 1]; px.b = data[p + 2]; px.a = data[p + 3]; p += 4;
            } else {
                switch (b1 & QOI_MASK_2) {
                    case QOI_OP_INDEX:
                        px = index[b1];
                        break;
                    case QOI_OP_DIFF:
                        px.r = (unsigned char)(px.r + ((b1 >> 4) & 0x03) - 2);
                        px.g = (unsigned char)(px.g + ((b1 >> 2) & 0x03) - 2);
                        px.b = (unsigned char)(px.b + (b1 & 0x03) - 2);
                        break;
                    case QOI_OP_LUMA: {
                        int b2 = data[p++];
                        int vg = (b1 & 0x3f) - 32;
                        px.r = (unsigned char)(px.r + vg + ((b2 >> 4) & 0x0f) - 8);
                        px.g = (unsigned char)(px.g + vg);
                        px.b = (unsigned char)(px.b + vg + (b2 & 0x0f) - 8);
                        break;
                    }
                    case QOI_OP_RUN:
                        run = (b1 & 0x3f);
                        break;
                    default:
                        break;
                }
            }
            index[qhash(px)] = px;
        }

        size_t o = (size_t)i * 4;
        out[o + 0] = px.r;
        out[o + 1] = px.g;
        out[o + 2] = px.b;
        out[o + 3] = px.a;
    }

    /* QOI 存储的行序是自上而下，GL 纹理坐标原点在左下：
     * 这里直接垂直翻转，令 UV (0,0) 对应图像左上角，与精灵表直觉一致。 */
    size_t stride = (size_t)w * 4;
    unsigned char* tmp = (unsigned char*)malloc(stride);
    if (tmp) {
        for (uint32_t y = 0; y < h / 2; y++) {
            unsigned char* a = out + (size_t)y * stride;
            unsigned char* b = out + (size_t)(h - 1 - y) * stride;
            memcpy(tmp, a, stride);
            memcpy(a, b, stride);
            memcpy(b, tmp, stride);
        }
        free(tmp);
    }

    if (out_w) *out_w = (int)w;
    if (out_h) *out_h = (int)h;
    return out;
}