#include "k_gfx.h"
#include "k_log.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* 状态                                                               */
/* ------------------------------------------------------------------ */
static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLSurface g_surf = EGL_NO_SURFACE;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static EGLConfig  g_cfg = NULL;

static int g_sw = 1, g_sh = 1;          /* surface 像素尺寸 */
static int g_vw = 480, g_vh = 270;      /* 虚拟分辨率 */

static GLuint g_fbo = 0;
static GLuint g_fbo_tex = 0;
static int    g_fbo_w = 0, g_fbo_h = 0;

static GLuint g_post_prog = 0;
static GLuint g_post_vbo = 0;
static GLuint g_white = 0;
static GLint  g_u_tex = -1, g_u_res = -1, g_u_time = -1, g_u_aberr = -1, g_u_vig = -1,
              g_u_scan = -1, g_u_grain = -1, g_u_flash = -1, g_u_hurt = -1, g_u_fade = -1;

/* ------------------------------------------------------------------ */
/* 着色器工具                                                         */
/* ------------------------------------------------------------------ */
static GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        KLOGE("shader 编译失败: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint link_program(const char* vs, const char* fs) {
    GLuint v = compile(GL_VERTEX_SHADER, vs);
    GLuint f = compile(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        KLOGE("program 链接失败: %s", log);
        glDeleteProgram(p);
        p = 0;
    }
    glDeleteShader(v);
    glDeleteShader(f);
    return p;
}

/* ------------------------------------------------------------------ */
/* 后处理着色器                                                       */
/* ------------------------------------------------------------------ */
static const char* POST_VS =
    "#version 300 es\n"
    "layout(location=0) in vec2 aPos;\n"
    "out vec2 vUV;\n"
    "void main(){ vUV = aPos*0.5+0.5; gl_Position = vec4(aPos,0.0,1.0); }\n";

static const char* POST_FS =
    "#version 300 es\n"
    "precision mediump float;\n"
    "in vec2 vUV;\n"
    "out vec4 fragColor;\n"
    "uniform sampler2D uTex;\n"
    "uniform vec2  uRes;\n"
    "uniform float uTime;\n"
    "uniform float uAberr;\n"
    "uniform float uVig;\n"
    "uniform float uScan;\n"
    "uniform float uGrain;\n"
    "uniform float uFlash;\n"
    "uniform float uHurt;\n"
    "uniform float uFade;\n"
    "float hash(vec2 p){ return fract(sin(dot(p, vec2(12.9898,78.233))) * 43758.5453); }\n"
    "void main(){\n"
    "  vec2 uv = vUV;\n"
    "  vec2 d  = uv - 0.5;\n"
    "  float r2 = dot(d,d);\n"
    "  float ab = uAberr * (0.35 + r2*2.2) / max(uRes.x,1.0);\n"
    "  vec3 col;\n"
    "  col.r = texture(uTex, uv + d*ab).r;\n"
    "  col.g = texture(uTex, uv).g;\n"
    "  col.b = texture(uTex, uv - d*ab).b;\n"
    "  float s = 0.5 + 0.5*sin(uv.y*uRes.y*3.14159);\n"
    "  col *= 1.0 - uScan*(1.0-s)*0.28;\n"
    "  float v = smoothstep(0.95, 0.18, r2*1.75);\n"
    "  col *= mix(1.0, v, uVig);\n"
    "  float g = hash(uv*uRes + fract(uTime)*91.7);\n"
    "  col += (g-0.5)*uGrain;\n"
    "  float edge = smoothstep(0.06, 0.30, r2);\n"
    "  col = mix(col, vec3(0.78,0.09,0.11), uHurt*edge*1.15);\n"
    "  col = mix(col, vec3(1.0,0.97,0.93), uFlash);\n"
    "  col *= (1.0 - uFade);\n"
    "  fragColor = vec4(col, 1.0);\n"
    "}\n";

/* ------------------------------------------------------------------ */
/* EGL                                                                */
/* ------------------------------------------------------------------ */
static bool egl_bringup(ANativeWindow* window) {
    g_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (g_dpy == EGL_NO_DISPLAY) { KLOGE("eglGetDisplay 失败"); return false; }
    if (!eglInitialize(g_dpy, NULL, NULL)) { KLOGE("eglInitialize 失败"); return false; }

    const EGLint cfg_attr[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 0, EGL_STENCIL_SIZE, 0,
        EGL_NONE
    };
    EGLint num = 0;
    if (!eglChooseConfig(g_dpy, cfg_attr, &g_cfg, 1, &num) || num < 1) {
        KLOGE("eglChooseConfig 失败");
        return false;
    }

    const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    g_ctx = eglCreateContext(g_dpy, g_cfg, EGL_NO_CONTEXT, ctx_attr);
    if (g_ctx == EGL_NO_CONTEXT) { KLOGE("eglCreateContext 失败"); return false; }

    g_surf = eglCreateWindowSurface(g_dpy, g_cfg, window, NULL);
    if (g_surf == EGL_NO_SURFACE) { KLOGE("eglCreateWindowSurface 失败"); return false; }

    if (!eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) { KLOGE("eglMakeCurrent 失败"); return false; }

    EGLint w = 0, h = 0;
    eglQuerySurface(g_dpy, g_surf, EGL_WIDTH, &w);
    eglQuerySurface(g_dpy, g_surf, EGL_HEIGHT, &h);
    g_sw = w > 0 ? w : 1;
    g_sh = h > 0 ? h : 1;
    return true;
}

bool k_gfx_init(ANativeWindow* window) {
    if (!egl_bringup(window)) return false;

    KLOGI("GPU: %s | %s", glGetString(GL_VENDOR), glGetString(GL_RENDERER));
    KLOGI("GL : %s", glGetString(GL_VERSION));

    g_post_prog = link_program(POST_VS, POST_FS);
    if (!g_post_prog) return false;

    g_u_tex   = glGetUniformLocation(g_post_prog, "uTex");
    g_u_res   = glGetUniformLocation(g_post_prog, "uRes");
    g_u_time  = glGetUniformLocation(g_post_prog, "uTime");
    g_u_aberr = glGetUniformLocation(g_post_prog, "uAberr");
    g_u_vig   = glGetUniformLocation(g_post_prog, "uVig");
    g_u_scan  = glGetUniformLocation(g_post_prog, "uScan");
    g_u_grain = glGetUniformLocation(g_post_prog, "uGrain");
    g_u_flash = glGetUniformLocation(g_post_prog, "uFlash");
    g_u_hurt  = glGetUniformLocation(g_post_prog, "uHurt");
    g_u_fade  = glGetUniformLocation(g_post_prog, "uFade");

    const float quad[] = {
        -1.f, -1.f,  1.f, -1.f,  1.f, 1.f,
        -1.f, -1.f,  1.f,  1.f, -1.f, 1.f
    };
    glGenBuffers(1, &g_post_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_post_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    return true;
}

void k_gfx_shutdown(void) {
    if (g_dpy == EGL_NO_DISPLAY) return;
    if (g_post_prog) { glDeleteProgram(g_post_prog); g_post_prog = 0; }
    if (g_post_vbo) { glDeleteBuffers(1, &g_post_vbo); g_post_vbo = 0; }
    if (g_white) { glDeleteTextures(1, &g_white); g_white = 0; }
    if (g_fbo) { glDeleteFramebuffers(1, &g_fbo); g_fbo = 0; }
    if (g_fbo_tex) { glDeleteTextures(1, &g_fbo_tex); g_fbo_tex = 0; }

    eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (g_surf != EGL_NO_SURFACE) eglDestroySurface(g_dpy, g_surf);
    if (g_ctx != EGL_NO_CONTEXT) eglDestroyContext(g_dpy, g_ctx);
    eglTerminate(g_dpy);

    g_dpy = EGL_NO_DISPLAY;
    g_surf = EGL_NO_SURFACE;
    g_ctx = EGL_NO_CONTEXT;
}

void k_gfx_resize(int w, int h) {
    if (w > 0) g_sw = w;
    if (h > 0) g_sh = h;
}

int k_gfx_surface_w(void) { return g_sw; }
int k_gfx_surface_h(void) { return g_sh; }

/* ------------------------------------------------------------------ */
/* 离屏目标                                                           */
/* ------------------------------------------------------------------ */
static void ensure_fbo(int w, int h) {
    if (g_fbo && g_fbo_w == w && g_fbo_h == h) return;
    if (g_fbo) { glDeleteFramebuffers(1, &g_fbo); g_fbo = 0; }
    if (g_fbo_tex) { glDeleteTextures(1, &g_fbo_tex); g_fbo_tex = 0; }

    glGenTextures(1, &g_fbo_tex);
    glBindTexture(GL_TEXTURE_2D, g_fbo_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &g_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_fbo_tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        KLOGE("FBO 不完整 (%dx%d)", w, h);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    g_fbo_w = w;
    g_fbo_h = h;
}

void k_gfx_begin(int virtual_w, int virtual_h) {
    g_vw = virtual_w > 0 ? virtual_w : 480;
    g_vh = virtual_h > 0 ? virtual_h : 270;
    ensure_fbo(g_vw, g_vh);
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
    glViewport(0, 0, g_vw, g_vh);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.02f, 0.025f, 0.035f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void k_gfx_end(const k_post* post) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    float sx = (float)g_sw / (float)g_vw;
    float sy = (float)g_sh / (float)g_vh;
    float s = sx < sy ? sx : sy;
    int vpw = (int)(g_vw * s + 0.5f);
    int vph = (int)(g_vh * s + 0.5f);
    int vpx = (g_sw - vpw) / 2;
    int vpy = (g_sh - vph) / 2;

    glViewport(0, 0, g_sw, g_sh);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport(vpx, vpy, vpw, vph);

    if (!g_post_prog) return;
    glDisable(GL_BLEND);
    glUseProgram(g_post_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_fbo_tex);
    glUniform1i(g_u_tex, 0);
    glUniform2f(g_u_res, (float)g_vw, (float)g_vh);
    glUniform1f(g_u_time, post ? post->time : 0.0f);
    glUniform1f(g_u_aberr, post ? post->aberr : 1.0f);
    glUniform1f(g_u_vig, post ? post->vignette : 0.55f);
    glUniform1f(g_u_scan, post ? post->scan : 0.25f);
    glUniform1f(g_u_grain, post ? post->grain : 0.035f);
    glUniform1f(g_u_flash, post ? post->flash : 0.0f);
    glUniform1f(g_u_hurt, post ? post->hurt : 0.0f);
    glUniform1f(g_u_fade, post ? post->fade : 0.0f);

    glBindBuffer(GL_ARRAY_BUFFER, g_post_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glUseProgram(0);
    glEnable(GL_BLEND);
}

void k_gfx_swap(void) {
    if (g_dpy != EGL_NO_DISPLAY && g_surf != EGL_NO_SURFACE) eglSwapBuffers(g_dpy, g_surf);
}

/* ------------------------------------------------------------------ */
/* 纹理                                                               */
/* ------------------------------------------------------------------ */
GLuint k_gfx_make_texture(int w, int h, const void* rgba) {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    return t;
}

void k_gfx_free_texture(GLuint tex) {
    if (tex) glDeleteTextures(1, &tex);
}

GLuint k_gfx_white_texture(void) {
    if (!g_white) {
        const unsigned char px[4] = { 255, 255, 255, 255 };
        g_white = k_gfx_make_texture(1, 1, px);
    }
    return g_white;
}

/* ------------------------------------------------------------------ */
/* GPU 探测                                                           */
/* ------------------------------------------------------------------ */
bool k_gfx_probe(char* out, int out_size) {
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY) return false;
    if (!eglInitialize(dpy, NULL, NULL)) return false;

    const EGLint cfg_attr[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_NONE
    };
    EGLConfig cfg = NULL;
    EGLint num = 0;
    if (!eglChooseConfig(dpy, cfg_attr, &cfg, 1, &num) || num < 1) return false;

    const EGLint pb_attr[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
    EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pb_attr);
    if (pb == EGL_NO_SURFACE) return false;

    const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
    if (ctx == EGL_NO_CONTEXT) { eglDestroySurface(dpy, pb); return false; }

    bool ok = eglMakeCurrent(dpy, pb, pb, ctx);
    if (ok) {
        const char* vendor = (const char*)glGetString(GL_VENDOR);
        const char* renderer = (const char*)glGetString(GL_RENDERER);
        const char* version = (const char*)glGetString(GL_VERSION);
        GLint maxtex = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxtex);
        snprintf(out, (size_t)out_size,
                 "GPU   %s\nAPI   %s\nGLES  %s\nMAXTEX %d",
                 renderer ? renderer : "?", version ? version : "?",
                 vendor ? vendor : "?", (int)maxtex);
    }

    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(dpy, ctx);
    eglDestroySurface(dpy, pb);
    eglTerminate(dpy);
    return ok;
}