#include "k_batch.h"
#include "k_log.h"

#define BATCH_MAX_QUADS 4096
#define BATCH_MAX_VERTS (BATCH_MAX_QUADS * 4)

typedef struct { float x, y, u, v, r, g, b, a; } kvert;

static kvert  g_verts[BATCH_MAX_VERTS];
static GLuint g_vbo = 0, g_ibo = 0, g_vao = 0, g_prog = 0;
static GLint  g_u_res = -1, g_u_tex = -1;
static int    g_count = 0;
static GLuint g_cur_tex = 0;
static kblend g_cur_blend = KBLEND_ALPHA;
static int    g_vw = 480, g_vh = 270;
static int    g_draw_calls = 0, g_quad_total = 0;

static const char* VS =
    "#version 300 es\n"
    "layout(location=0) in vec2 aPos;\n"
    "layout(location=1) in vec2 aUV;\n"
    "layout(location=2) in vec4 aCol;\n"
    "uniform vec2 uRes;\n"
    "out vec2 vUV;\n"
    "out vec4 vCol;\n"
    "void main(){\n"
    "  vec2 ndc = vec2(aPos.x/uRes.x*2.0-1.0, 1.0-aPos.y/uRes.y*2.0);\n"
    "  vUV = aUV; vCol = aCol;\n"
    "  gl_Position = vec4(ndc, 0.0, 1.0);\n"
    "}\n";

static const char* FS =
    "#version 300 es\n"
    "precision mediump float;\n"
    "in vec2 vUV;\n"
    "in vec4 vCol;\n"
    "uniform sampler2D uTex;\n"
    "out vec4 fragColor;\n"
    "void main(){ fragColor = texture(uTex, vUV) * vCol; }\n";

static GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        KLOGE("batch shader: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool k_batch_init(void) {
    GLuint v = compile(GL_VERTEX_SHADER, VS);
    GLuint f = compile(GL_FRAGMENT_SHADER, FS);
    if (!v || !f) return false;
    g_prog = glCreateProgram();
    glAttachShader(g_prog, v);
    glAttachShader(g_prog, f);
    glLinkProgram(g_prog);
    GLint ok = 0;
    glGetProgramiv(g_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(g_prog, sizeof(log), NULL, log);
        KLOGE("batch link: %s", log);
        return false;
    }
    glDeleteShader(v);
    glDeleteShader(f);

    g_u_res = glGetUniformLocation(g_prog, "uRes");
    g_u_tex = glGetUniformLocation(g_prog, "uTex");

    /* 索引缓冲：0,1,2, 2,3,0 */
    unsigned short* idx = (unsigned short*)malloc(sizeof(unsigned short) * BATCH_MAX_QUADS * 6);
    if (!idx) return false;
    for (int i = 0; i < BATCH_MAX_QUADS; i++) {
        unsigned short base = (unsigned short)(i * 4);
        idx[i * 6 + 0] = base;
        idx[i * 6 + 1] = (unsigned short)(base + 1);
        idx[i * 6 + 2] = (unsigned short)(base + 2);
        idx[i * 6 + 3] = base;
        idx[i * 6 + 4] = (unsigned short)(base + 2);
        idx[i * 6 + 5] = (unsigned short)(base + 3);
    }

    glGenVertexArrays(1, &g_vao);
    glBindVertexArray(g_vao);

    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kvert) * BATCH_MAX_VERTS, NULL, GL_DYNAMIC_DRAW);

    glGenBuffers(1, &g_ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(unsigned short) * BATCH_MAX_QUADS * 6, idx, GL_STATIC_DRAW);
    free(idx);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(kvert), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(kvert), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(kvert), (void*)(4 * sizeof(float)));

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    return true;
}

void k_batch_shutdown(void) {
    if (g_vbo) glDeleteBuffers(1, &g_vbo);
    if (g_ibo) glDeleteBuffers(1, &g_ibo);
    if (g_vao) glDeleteVertexArrays(1, &g_vao);
    if (g_prog) glDeleteProgram(g_prog);
    g_vbo = g_ibo = g_vao = g_prog = 0;
}

void k_batch_begin(int virtual_w, int virtual_h) {
    g_vw = virtual_w;
    g_vh = virtual_h;
    g_count = 0;
    g_draw_calls = 0;
    g_quad_total = 0;
    g_cur_tex = 0;
    g_cur_blend = KBLEND_ALPHA;
}

void k_batch_set_blend(kblend mode) {
    if (mode == g_cur_blend) return;
    k_batch_flush();
    g_cur_blend = mode;
}

static void apply_blend(void) {
    switch (g_cur_blend) {
        case KBLEND_ADD:  glBlendFunc(GL_SRC_ALPHA, GL_ONE); break;
        case KBLEND_NONE: glBlendFunc(GL_ONE, GL_ZERO); break;
        default:          glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); break;
    }
}

void k_batch_flush(void) {
    if (g_count == 0) return;

    glUseProgram(g_prog);
    glUniform2f(g_u_res, (float)g_vw, (float)g_vh);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_cur_tex);
    glUniform1i(g_u_tex, 0);
    apply_blend();

    glBindVertexArray(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kvert) * g_count * 4, g_verts);
    glDrawElements(GL_TRIANGLES, g_count * 6, GL_UNSIGNED_SHORT, (void*)0);
    glBindVertexArray(0);

    g_draw_calls++;
    g_quad_total += g_count;
    g_count = 0;
}

void k_batch_end(void) {
    k_batch_flush();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

static void emit(const float* xs, const float* ys, float u0, float v0, float u1, float v1, kcolor c) {
    if (g_count >= BATCH_MAX_QUADS) k_batch_flush();
    kvert* v = &g_verts[g_count * 4];
    v[0].x = xs[0]; v[0].y = ys[0]; v[0].u = u0; v[0].v = v0;
    v[1].x = xs[1]; v[1].y = ys[1]; v[1].u = u1; v[1].v = v0;
    v[2].x = xs[2]; v[2].y = ys[2]; v[2].u = u1; v[2].v = v1;
    v[3].x = xs[3]; v[3].y = ys[3]; v[3].u = u0; v[3].v = v1;
    for (int i = 0; i < 4; i++) {
        v[i].r = c.r; v[i].g = c.g; v[i].b = c.b; v[i].a = c.a;
    }
    g_count++;
}

void k_batch_uv(GLuint tex, float x, float y, float w, float h,
                float u0, float v0, float u1, float v1, kcolor c) {
    if (tex != g_cur_tex) { k_batch_flush(); g_cur_tex = tex; }
    float xs[4] = { x, x + w, x + w, x };
    float ys[4] = { y, y, y + h, y + h };
    emit(xs, ys, u0, v0, u1, v1, c);
}

void k_batch_quad(GLuint tex, float x, float y, float w, float h, kcolor c) {
    k_batch_uv(tex, x, y, w, h, 0.f, 0.f, 1.f, 1.f, c);
}

void k_batch_uv_pivot(GLuint tex, float x, float y, float w, float h,
                      float u0, float v0, float u1, float v1,
                      float ox, float oy, float rot, kcolor c) {
    if (tex != g_cur_tex) { k_batch_flush(); g_cur_tex = tex; }
    float cs = cosf(rot), sn = sinf(rot);
    float lx[4] = { -ox, w - ox, w - ox, -ox };
    float ly[4] = { -oy, -oy, h - oy, h - oy };
    float xs[4], ys[4];
    for (int i = 0; i < 4; i++) {
        xs[i] = x + lx[i] * cs - ly[i] * sn;
        ys[i] = y + lx[i] * sn + ly[i] * cs;
    }
    emit(xs, ys, u0, v0, u1, v1, c);
}

int k_batch_draw_calls(void) { return g_draw_calls; }
int k_batch_quads(void) { return g_quad_total + g_count; }