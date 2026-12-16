#include <stdint.h>
#include <stddef.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "gpu_gles.h"

extern void *malloc(size_t);
extern void free(void *);
extern int __android_log_print(int, const char *, const char *, ...);
typedef struct { long tv_sec, tv_nsec; } GpuTs;
extern int clock_gettime(int, GpuTs *);

static uint64_t g_frame_seq;
static uint32_t g_draws, g_vbo_hits, g_tex_hits, g_shaders;
static uint64_t g_warn_vop_mask, g_warn_sop_mask;
static uint32_t g_bad_blends;
static uint64_t g_ns_fbo, g_ns_vp, g_ns_ibo, g_ns_vbo, g_ns_tex, g_ns_gl;
static uint32_t g_c_imiss, g_c_vmiss, g_c_tmiss, g_c_sparse, g_c_2d, g_c_3d;
static uint64_t now_ns(void) {
    GpuTs ts; clock_gettime(1, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

// ---------------------------------------------------------------------------
// Tiny freestanding string builder for GLSL source generation
// ---------------------------------------------------------------------------
typedef struct {
    char *buf;
    size_t len, cap;
} Sb;

static void sb_append_n(Sb *s, const char *p, size_t n) {
    if (s->len + n + 1 >= s->cap) return;
    for (size_t i = 0; i < n; i++) s->buf[s->len++] = p[i];
    s->buf[s->len] = 0;
}
static void sb_s(Sb *s, const char *p) {
    size_t n = 0; while (p[n]) n++;
    sb_append_n(s, p, n);
}
static void sb_c(Sb *s, char c) { sb_append_n(s, &c, 1); }
static void sb_u(Sb *s, uint32_t v) {
    char tmp[16]; int n = 0;
    do { tmp[n++] = (char)('0' + (v % 10)); v /= 10; } while (v);
    while (n--) sb_c(s, tmp[n]);
}

// ---------------------------------------------------------------------------
// EGL & core GL state
// ---------------------------------------------------------------------------
static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLConfig  g_cfg;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static EGLSurface g_pbuf = EGL_NO_SURFACE;
static EGLSurface g_win_surf = EGL_NO_SURFACE;
static void      *g_win_handle;
static int        g_win_w = 1280, g_win_h = 720;
static int        g_init_ok = -1;

static GLuint g_vao, g_bound_vao = ~0u, g_vp_ubo, g_quad_vbo, g_scratch_fb_tex, g_white_tex;
static uint32_t g_scratch_fb_w, g_scratch_fb_h;
static uint8_t g_vp_const_valid;
static uint64_t g_warn_fp_op_mask;

static GLuint g_prog_2d, g_prog_fixed3d, g_prog_yuv, g_prog_present;
static GLint  g_2d_xform, g_2d_tscale, g_2d_tex, g_2d_hastex, g_2d_aop, g_2d_aref, g_2d_modalpha;
static GLint  g_f3d_tscale, g_f3d_tex, g_f3d_hastex, g_f3d_aop, g_f3d_aref, g_f3d_modalpha;
static GLint  g_yuv_y, g_yuv_u, g_yuv_v, g_pres_tex;
static GLuint g_yuv_tex[3];

enum {
    STREAM_VBO_SZ = 8u * 1024u * 1024u,
    STREAM_IBO_SZ = 4u * 1024u * 1024u,
};
static GLuint g_stream_vbo, g_stream_ibo;
static uint32_t g_stream_vpos, g_stream_ipos;

static const char *COMMON_FS =
    "#version 300 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "uniform highp sampler2D uTex;\n"
    "uniform int uHasTex;\n"
    "uniform int uAlphaOp;\n"
    "uniform float uAlphaRef;\n"
    "uniform int uModAlpha;\n"
    "in vec4 vCol;\n"
    "in vec2 vUV;\n"
    "out vec4 outColor;\n"
    "void main() {\n"
    "    vec4 c = vCol;\n"
    "    if (uHasTex != 0) {\n"
    "        vec4 t = texture(uTex, vUV);\n"
    "        c = (uModAlpha != 0) ? (t * vCol) : vec4(t.rgb * vCol.rgb, t.a);\n"
    "    }\n"
    "    if (uAlphaOp != 0) {\n"
    "        if (uAlphaOp == 8) {\n"
    "            if (c.a <= 0.002) discard;\n"
    "        } else {\n"
    "            float a = floor(c.a * 255.0 + 0.5);\n"
    "            bool pass = true;\n"
    "            if (uAlphaOp == 1) pass = false;\n"
    "            else if (uAlphaOp == 2) pass = (a < uAlphaRef);\n"
    "            else if (uAlphaOp == 3) pass = (a == uAlphaRef);\n"
    "            else if (uAlphaOp == 4) pass = (a <= uAlphaRef);\n"
    "            else if (uAlphaOp == 5) pass = (a > uAlphaRef);\n"
    "            else if (uAlphaOp == 6) pass = (a != uAlphaRef);\n"
    "            else if (uAlphaOp == 7) pass = (a >= uAlphaRef);\n"
    "            if (!pass) discard;\n"
    "        }\n"
    "    }\n"
    "    outColor = c;\n"
    "}\n";

static GLuint compile_shader(GLenum type, const char *src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, 0);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512]; GLsizei n = 0;
        glGetShaderInfoLog(sh, sizeof(log) - 1, &n, log);
        log[n] = 0;
        __android_log_print(6, "CellGPU", "Shader compile fail (%s): %s",
                            type == GL_VERTEX_SHADER ? "VS" : "FS", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static GLuint link_program(const char *vs_src, const char *fs_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    if (!vs) return 0;
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!fs) { glDeleteShader(vs); return 0; }
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512]; GLsizei n = 0;
        glGetProgramInfoLog(p, sizeof(log) - 1, &n, log);
        log[n] = 0;
        __android_log_print(6, "CellGPU", "Program link fail: %s", log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

static int init_resources(void) {
    glGenVertexArrays(1, &g_vao);
    glBindVertexArray(g_vao);
    g_bound_vao = g_vao;

    glGenBuffers(1, &g_vp_ubo);
    glBindBuffer(GL_UNIFORM_BUFFER, g_vp_ubo);
    glBufferData(GL_UNIFORM_BUFFER, 468u * 16u, 0, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, g_vp_ubo);

    glGenBuffers(1, &g_stream_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_stream_vbo);
    glBufferData(GL_ARRAY_BUFFER, STREAM_VBO_SZ, 0, GL_STREAM_DRAW);

    glGenBuffers(1, &g_stream_ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g_stream_ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, STREAM_IBO_SZ, 0, GL_STREAM_DRAW);

    static const float quad_verts[16] = {
        -1.f, -1.f, 0.f, 0.f,
         1.f, -1.f, 1.f, 0.f,
        -1.f,  1.f, 0.f, 1.f,
         1.f,  1.f, 1.f, 1.f,
    };
    glGenBuffers(1, &g_quad_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_quad_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad_verts), quad_verts, GL_STATIC_DRAW);

    const char *vs_2d =
        "#version 300 es\n"
        "precision highp float;\n"
        "layout(location=0) in vec4 aPos;\n"
        "layout(location=3) in vec4 aCol;\n"
        "layout(location=8) in vec4 aUV;\n"
        "uniform vec4 uXform;\n"
        "uniform vec2 uTScale;\n"
        "out vec4 vCol;\n"
        "out vec2 vUV;\n"
        "void main() {\n"
        "    gl_Position = vec4(aPos.x * uXform.x + uXform.y, aPos.y * uXform.z + uXform.w, 0.0, 1.0);\n"
        "    vCol = aCol;\n"
        "    vUV = aUV.xy * uTScale;\n"
        "}\n";
    g_prog_2d = link_program(vs_2d, COMMON_FS);
    if (!g_prog_2d) return 0;
    g_2d_xform = glGetUniformLocation(g_prog_2d, "uXform");
    g_2d_tscale = glGetUniformLocation(g_prog_2d, "uTScale");
    g_2d_tex = glGetUniformLocation(g_prog_2d, "uTex");
    g_2d_hastex = glGetUniformLocation(g_prog_2d, "uHasTex");
    g_2d_aop = glGetUniformLocation(g_prog_2d, "uAlphaOp");
    g_2d_aref = glGetUniformLocation(g_prog_2d, "uAlphaRef");
    g_2d_modalpha = glGetUniformLocation(g_prog_2d, "uModAlpha");

    const char *vs_fixed3d =
        "#version 300 es\n"
        "precision highp float;\n"
        "layout(location=0) in vec4 aPos;\n"
        "layout(location=3) in vec4 aCol;\n"
        "layout(location=8) in vec4 aUV;\n"
        "layout(std140) uniform VPConst { vec4 c[468]; };\n"
        "uniform vec2 uTScale;\n"
        "out vec4 vCol;\n"
        "out vec2 vUV;\n"
        "void main() {\n"
        "    vec4 m = aPos.x * c[12] + aPos.y * c[13] + aPos.z * c[14] + c[15];\n"
        "    vec4 v = m.x * c[4] + m.y * c[5] + m.z * c[6] + m.w * c[7];\n"
        "    vec4 o = v.x * c[0] + v.y * c[1] + v.z * c[2] + v.w * c[3];\n"
        "    gl_Position = vec4(o.x, -o.y, 2.0 * o.z - o.w, o.w);\n"
        "    vCol = aCol;\n"
        "    vUV = aUV.xy * uTScale;\n"
        "}\n";
    g_prog_fixed3d = link_program(vs_fixed3d, COMMON_FS);
    if (!g_prog_fixed3d) return 0;
    GLuint blk = glGetUniformBlockIndex(g_prog_fixed3d, "VPConst");
    if (blk != GL_INVALID_INDEX) glUniformBlockBinding(g_prog_fixed3d, blk, 0);
    g_f3d_tscale = glGetUniformLocation(g_prog_fixed3d, "uTScale");
    g_f3d_tex = glGetUniformLocation(g_prog_fixed3d, "uTex");
    g_f3d_hastex = glGetUniformLocation(g_prog_fixed3d, "uHasTex");
    g_f3d_aop = glGetUniformLocation(g_prog_fixed3d, "uAlphaOp");
    g_f3d_aref = glGetUniformLocation(g_prog_fixed3d, "uAlphaRef");
    g_f3d_modalpha = glGetUniformLocation(g_prog_fixed3d, "uModAlpha");

    const char *vs_quad =
        "#version 300 es\n"
        "precision highp float;\n"
        "layout(location=0) in vec4 aQuad;\n"
        "out vec2 vUV;\n"
        "void main() {\n"
        "    gl_Position = vec4(aQuad.xy, 0.0, 1.0);\n"
        "    vUV = aQuad.zw;\n"
        "}\n";
    const char *fs_yuv =
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform sampler2D uY;\n"
        "uniform sampler2D uU;\n"
        "uniform sampler2D uV;\n"
        "in vec2 vUV;\n"
        "out vec4 outColor;\n"
        "void main() {\n"
        "    float y = texture(uY, vUV).r * 255.0 - 16.0;\n"
        "    float u = texture(uU, vUV).r * 255.0 - 128.0;\n"
        "    float v = texture(uV, vUV).r * 255.0 - 128.0;\n"
        "    float r = clamp((298.0 * y + 409.0 * v + 128.0) / (256.0 * 255.0), 0.0, 1.0);\n"
        "    float g = clamp((298.0 * y - 100.0 * u - 208.0 * v + 128.0) / (256.0 * 255.0), 0.0, 1.0);\n"
        "    float b = clamp((298.0 * y + 516.0 * u + 128.0) / (256.0 * 255.0), 0.0, 1.0);\n"
        "    outColor = vec4(r, g, b, 1.0);\n"
        "}\n";
    g_prog_yuv = link_program(vs_quad, fs_yuv);
    if (!g_prog_yuv) return 0;
    g_yuv_y = glGetUniformLocation(g_prog_yuv, "uY");
    g_yuv_u = glGetUniformLocation(g_prog_yuv, "uU");
    g_yuv_v = glGetUniformLocation(g_prog_yuv, "uV");

    const char *vs_pres =
        "#version 300 es\n"
        "precision highp float;\n"
        "layout(location=0) in vec4 aQuad;\n"
        "out vec2 vUV;\n"
        "void main() {\n"
        "    gl_Position = vec4(aQuad.xy, 0.0, 1.0);\n"
        "    vUV = vec2(aQuad.z, 1.0 - aQuad.w);\n"
        "}\n";
    const char *fs_pres =
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform sampler2D uTex;\n"
        "in vec2 vUV;\n"
        "out vec4 outColor;\n"
        "void main() {\n"
        "    outColor = vec4(texture(uTex, vUV).rgb, 1.0);\n"
        "}\n";
    g_prog_present = link_program(vs_pres, fs_pres);
    if (!g_prog_present) return 0;
    g_pres_tex = glGetUniformLocation(g_prog_present, "uTex");

    glGenTextures(3, g_yuv_tex);
    for (int i = 0; i < 3; i++) {
        uint32_t w = i == 0 ? 640 : 320, h = i == 0 ? 480 : 240;
        glBindTexture(GL_TEXTURE_2D, g_yuv_tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, 0);
    }

    static const uint32_t white_px = 0xffffffffu;
    glGenTextures(1, &g_white_tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_white_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &white_px);

    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDepthRangef(0.0f, 1.0f);
    return 1;
}

static int ensure_egl(void) {
    if (g_init_ok >= 0) return g_init_ok;
    g_dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (g_dpy == EGL_NO_DISPLAY || !eglInitialize(g_dpy, 0, 0)) {
        __android_log_print(6, "CellGPU", "eglInitialize failed: 0x%x", eglGetError());
        g_init_ok = 0; return 0;
    }
    static const EGLint cfg_attr[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLint ncfg = 0;
    if (!eglChooseConfig(g_dpy, cfg_attr, &g_cfg, 1, &ncfg) || !ncfg) {
        __android_log_print(6, "CellGPU", "eglChooseConfig failed: 0x%x", eglGetError());
        g_init_ok = 0; return 0;
    }
    static const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    g_ctx = eglCreateContext(g_dpy, g_cfg, EGL_NO_CONTEXT, ctx_attr);
    if (g_ctx == EGL_NO_CONTEXT) {
        __android_log_print(6, "CellGPU", "eglCreateContext ES3 failed: 0x%x", eglGetError());
        g_init_ok = 0; return 0;
    }
    static const EGLint pbuf_attr[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
    g_pbuf = eglCreatePbufferSurface(g_dpy, g_cfg, pbuf_attr);
    if (g_pbuf == EGL_NO_SURFACE || !eglMakeCurrent(g_dpy, g_pbuf, g_pbuf, g_ctx)) {
        __android_log_print(6, "CellGPU", "eglMakeCurrent pbuffer failed: 0x%x", eglGetError());
        g_init_ok = 0; return 0;
    }
    if (!init_resources()) { g_init_ok = 0; return 0; }
    __android_log_print(4, "CellGPU", "GLES initialized: %s | %s",
                        glGetString(GL_RENDERER), glGetString(GL_VERSION));
    g_init_ok = 1;
    return 1;
}

void gpu_gles_set_window(void *native_win) {
    if (!ensure_egl()) return;
    if (g_win_handle == native_win && g_win_surf != EGL_NO_SURFACE) return;
    eglMakeCurrent(g_dpy, g_pbuf, g_pbuf, g_ctx);
    if (g_win_surf != EGL_NO_SURFACE) {
        eglDestroySurface(g_dpy, g_win_surf);
        g_win_surf = EGL_NO_SURFACE;
    }
    g_win_handle = native_win;
    if (native_win) {
        g_win_surf = eglCreateWindowSurface(g_dpy, g_cfg, (EGLNativeWindowType)native_win, 0);
        if (g_win_surf != EGL_NO_SURFACE && eglMakeCurrent(g_dpy, g_win_surf, g_win_surf, g_ctx)) {
            eglSwapInterval(g_dpy, 0);
            eglQuerySurface(g_dpy, g_win_surf, EGL_WIDTH, &g_win_w);
            eglQuerySurface(g_dpy, g_win_surf, EGL_HEIGHT, &g_win_h);
            __android_log_print(4, "CellGPU", "EGL window bound %dx%d", g_win_w, g_win_h);
        } else {
            __android_log_print(6, "CellGPU", "eglCreateWindowSurface failed: 0x%x", eglGetError());
            if (g_win_surf != EGL_NO_SURFACE) eglDestroySurface(g_dpy, g_win_surf);
            g_win_surf = EGL_NO_SURFACE;
            eglMakeCurrent(g_dpy, g_pbuf, g_pbuf, g_ctx);
        }
    }
}

// ---------------------------------------------------------------------------
// Fast VRAM sampling hash & FBO pool
// ---------------------------------------------------------------------------
static uint64_t sample_hash_mem(const uint8_t *p, uint32_t span) {
    if (!p || !span) return 0;
    uint64_t h = 14695981039346656037ULL ^ span;
    if (span >= 4) {
        uint32_t step = span >> 3;
        if (step < 4) step = 4;
        for (uint32_t off = 0; off + 4 <= span; off += step) {
            uint32_t v; __builtin_memcpy(&v, p + off, 4);
            h = (h ^ v) * 1099511628211ULL;
        }
        uint32_t last; __builtin_memcpy(&last, p + span - 4, 4);
        h = (h ^ last) * 1099511628211ULL;
    }
    return h;
}

static uint64_t vram_img_hash(const uint8_t *p, uint32_t w, uint32_t h, uint32_t pitch) {
    uint64_t hash = 14695981039346656037ULL ^ ((uint64_t)w << 32) ^ h;
    if (!pitch) pitch = w * 4;
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t y = (i * h) >> 4, x = (i * 7919u) % w;
        uint32_t v; __builtin_memcpy(&v, p + y * pitch + x * 4, 4);
        hash = (hash ^ v) * 1099511628211ULL;
    }
    return hash;
}

enum { MAX_FBOS = 16 };
typedef struct {
    uint32_t off, w, h;
    GLuint fbo, tex, depth_rb;
    uint64_t cpu_hash, last_used;
    uint8_t gpu_owned;
} FboEntry;

static FboEntry g_fbos[MAX_FBOS];
static FboEntry *g_cur_fbo;
static uint32_t g_bound_fb = ~0u;
static int g_active_tex = 0;
static GLuint g_cur_tex[3] = { ~0u, ~0u, ~0u };
static int g_cur_depth_write = -1;
static void bind_tex_unit_cached(int unit, GLuint tex);
static void bind_tex0_cached(GLuint tex) { bind_tex_unit_cached(0, tex); }

static uint8_t *g_tex_scratch;
static uint32_t g_tex_scratch_cap;

static uint8_t *ensure_tex_scratch(uint32_t bytes) {
    if (bytes <= g_tex_scratch_cap) return g_tex_scratch;
    uint8_t *nb = (uint8_t *)malloc(bytes);
    if (!nb) return 0;
    if (g_tex_scratch) free(g_tex_scratch);
    g_tex_scratch = nb;
    g_tex_scratch_cap = bytes;
    return nb;
}

static void argb_to_rgba_rows(uint8_t *dst, const uint8_t *src, uint32_t w, uint32_t h, uint32_t pitch) {
    if (!pitch) pitch = w * 4;
    for (uint32_t y = 0; y < h; y++) {
        const uint32_t *sp = (const uint32_t *)(src + y * pitch);
        uint32_t *dp = (uint32_t *)(dst + y * w * 4);
        for (uint32_t x = 0; x < w; x++) {
            uint32_t v = sp[x];
            dp[x] = (v >> 8) | (v << 24);
        }
    }
}

static FboEntry *find_fbo_by_off(uint32_t off) {
    for (int i = 0; i < MAX_FBOS; i++)
        if (g_fbos[i].fbo && g_fbos[i].off == off) return &g_fbos[i];
    return 0;
}

static FboEntry *get_or_create_fbo(uint8_t *vram, uint32_t vram_size, uint32_t off,
                                   uint32_t w, uint32_t h, uint32_t pitch, int init_from_cpu) {
    FboEntry *lru = &g_fbos[0];
    for (int i = 0; i < MAX_FBOS; i++) {
        if (g_fbos[i].fbo && g_fbos[i].off == off && g_fbos[i].w == w && g_fbos[i].h == h) {
            g_fbos[i].last_used = ++g_frame_seq;
            return &g_fbos[i];
        }
        if (g_fbos[i].fbo && g_fbos[i].off == off && (g_fbos[i].w != w || g_fbos[i].h != h)) {
            lru = &g_fbos[i];
            break;
        }
        if (!g_fbos[i].fbo) { lru = &g_fbos[i]; break; }
        if (g_fbos[i].last_used < lru->last_used) lru = &g_fbos[i];
    }
    if (lru->fbo) {
        for (int u = 0; u < 3; u++) if (g_cur_tex[u] == lru->tex) g_cur_tex[u] = ~0u;
        glDeleteTextures(1, &lru->tex);
        glDeleteRenderbuffers(1, &lru->depth_rb);
        glDeleteFramebuffers(1, &lru->fbo);
    }
    lru->off = off; lru->w = w; lru->h = h;
    lru->gpu_owned = 0; lru->last_used = ++g_frame_seq;

    glGenTextures(1, &lru->tex);
    bind_tex0_cached(lru->tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    uint32_t p = pitch ? pitch : w * 4;
    if (init_from_cpu && vram && off <= vram_size && (uint64_t)h * p <= vram_size - off) {
        uint8_t *tmp = ensure_tex_scratch(w * h * 4);
        if (tmp) {
            argb_to_rgba_rows(tmp, vram + off, w, h, p);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
            lru->cpu_hash = vram_img_hash(vram + off, w, h, p);
        } else {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        }
    } else {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        if (vram && off <= vram_size && (uint64_t)h * p <= vram_size - off)
            lru->cpu_hash = vram_img_hash(vram + off, w, h, p);
    }

    glGenRenderbuffers(1, &lru->depth_rb);
    glBindRenderbuffer(GL_RENDERBUFFER, lru->depth_rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);

    glGenFramebuffers(1, &lru->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, lru->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, lru->tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, lru->depth_rb);
    g_bound_fb = lru->fbo;
    g_cur_fbo = lru;
    glViewport(0, 0, w, h);
    glDepthMask(GL_TRUE);
    g_cur_depth_write = 1;
    glClearDepthf(1.0f);
    glClear(GL_DEPTH_BUFFER_BIT);
    return lru;
}

static void bind_fbo(FboEntry *f) {
    if (g_bound_fb != f->fbo || g_cur_fbo != f) {
        if (g_bound_fb != f->fbo) {
            glBindFramebuffer(GL_FRAMEBUFFER, f->fbo);
            g_bound_fb = f->fbo;
        }
        g_cur_fbo = f;
        glViewport(0, 0, f->w, f->h);
    }
}

// ---------------------------------------------------------------------------
// Cached GL pipeline state
// ---------------------------------------------------------------------------
static int g_cur_depth_en = -1, g_cur_blend_en = -1;
static GLenum g_cur_depth_func = 0, g_cur_blend_s = 0, g_cur_blend_d = 0, g_cur_blend_sa = 0, g_cur_blend_da = 0;
static GLenum g_cur_beq_rgb = GL_FUNC_ADD, g_cur_beq_a = GL_FUNC_ADD;
static uint32_t g_cur_cmask = 0x01010101u;
static GLuint g_cur_prog = ~0u;
static uint32_t g_enabled_attrs, g_defaulted_attrs;

typedef struct {
    int hastex, aop, modalpha, valid;
    float aref, ts;
} ProgUniformCache;
static ProgUniformCache g_2d_uc, g_f3d_uc;

static void apply_depth_write(int wr) {
    if (g_cur_depth_write != wr) {
        glDepthMask(wr ? GL_TRUE : GL_FALSE);
        g_cur_depth_write = wr;
    }
}

static void apply_color_mask(uint32_t cm) {
    uint32_t m = cm ? (cm & 0x01010101u) : 0x01010101u;
    if (cm == 0u) m = 0u;
    if (g_cur_cmask != m) {
        glColorMask((m >> 16) & 1u, (m >> 8) & 1u, m & 1u, (m >> 24) & 1u);
        g_cur_cmask = m;
    }
}

static GLenum valid_blend_eq(uint32_t eq) {
    if (eq == GL_FUNC_ADD || eq == GL_FUNC_SUBTRACT || eq == GL_FUNC_REVERSE_SUBTRACT ||
        eq == GL_MIN || eq == GL_MAX) return (GLenum)eq;
    return GL_FUNC_ADD;
}

static void apply_gl_state(const GpuGlesDraw *d) {
    apply_color_mask(d->is3d ? d->color_mask : 0x01010101u);
    int de = d->is3d && d->depth_en;
    if (g_cur_depth_en != de) {
        if (de) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        g_cur_depth_en = de;
    }
    if (de) {
        GLenum df = (d->depth_func >= 0x200 && d->depth_func <= 0x207) ? d->depth_func : GL_LESS;
        if (g_cur_depth_func != df) { glDepthFunc(df); g_cur_depth_func = df; }
        apply_depth_write(d->depth_write != 0);
    } else {
        apply_depth_write(0);
    }
    int be = d->blend_en != 0;
    if (g_cur_blend_en != be) {
        if (be) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        g_cur_blend_en = be;
    }
    if (be) {
        GLenum s = d->blend_s, dst = d->blend_d;
        int sok = (s <= 1 || (s >= 0x300 && s <= 0x308));
        int dok = (dst <= 1 || (dst >= 0x300 && dst <= 0x308));
        if (!sok || !dok) {
            if (++g_bad_blends == 1)
                __android_log_print(5, "CellGPU", "Fallback blend s=0x%x d=0x%x", s, dst);
            if (!sok) s = GL_SRC_ALPHA;
            if (!dok) dst = GL_ONE_MINUS_SRC_ALPHA;
        }
        GLenum sa = d->blend_sa, da = d->blend_da;
        if (!(sa <= 1 || (sa >= 0x300 && sa <= 0x308))) sa = s;
        if (!(da <= 1 || (da >= 0x300 && da <= 0x308))) da = dst;
        if (!d->is3d && d->surf_off < 0x1000000u) { sa = GL_ONE; da = GL_ONE_MINUS_SRC_ALPHA; }
        if (g_cur_blend_s != s || g_cur_blend_d != dst || g_cur_blend_sa != sa || g_cur_blend_da != da) {
            glBlendFuncSeparate(s, dst, sa, da);
            g_cur_blend_s = s; g_cur_blend_d = dst; g_cur_blend_sa = sa; g_cur_blend_da = da;
        }
        GLenum er = d->blend_eq ? valid_blend_eq(d->blend_eq & 0xffffu) : GL_FUNC_ADD;
        GLenum ea = d->blend_eq ? valid_blend_eq(d->blend_eq >> 16) : GL_FUNC_ADD;
        if (g_cur_beq_rgb != er || g_cur_beq_a != ea) {
            glBlendEquationSeparate(er, ea);
            g_cur_beq_rgb = er; g_cur_beq_a = ea;
        }
    }
}

static void use_prog_cached(GLuint p) {
    if (g_cur_prog != p) {
        glUseProgram(p);
        g_cur_prog = p;
    }
}

static void bind_tex_unit_cached(int unit, GLuint tex) {
    if (g_active_tex != unit) {
        glActiveTexture((GLenum)(GL_TEXTURE0 + unit));
        g_active_tex = unit;
    }
    if (g_cur_tex[unit] != tex) {
        glBindTexture(GL_TEXTURE_2D, tex);
        g_cur_tex[unit] = tex;
    }
}

static void bind_vao_cached(GLuint v) {
    if (g_bound_vao != v) {
        glBindVertexArray(v);
        g_bound_vao = v;
    }
}

static void sync_default_attrs(uint32_t keep_mask) {
    uint32_t need_def = ~keep_mask & ~g_defaulted_attrs;
    while (need_def) {
        uint32_t k = (uint32_t)__builtin_ctz(need_def);
        need_def &= need_def - 1u;
        if (k == 3) glVertexAttrib4f(k, 1.0f, 1.0f, 1.0f, 1.0f);
        else glVertexAttrib4f(k, 0.0f, 0.0f, 0.0f, 1.0f);
        g_defaulted_attrs |= 1u << k;
    }
    g_defaulted_attrs &= ~keep_mask;
}

static void sync_attr_mask(uint32_t keep_mask) {
    uint32_t turn_off = g_enabled_attrs & ~keep_mask;
    while (turn_off) {
        uint32_t k = (uint32_t)__builtin_ctz(turn_off);
        turn_off &= turn_off - 1u;
        glDisableVertexAttribArray(k);
    }
    sync_default_attrs(keep_mask);
    uint32_t turn_on = keep_mask & ~g_enabled_attrs;
    while (turn_on) {
        uint32_t k = (uint32_t)__builtin_ctz(turn_on);
        turn_on &= turn_on - 1u;
        glEnableVertexAttribArray(k);
    }
    g_enabled_attrs = keep_mask;
}

static void draw_quad_with_tex(GLuint prog, GLint u_tex, GLuint tex) {
    use_prog_cached(prog);
    if (g_cur_depth_en != 0) { glDisable(GL_DEPTH_TEST); g_cur_depth_en = 0; }
    apply_depth_write(0);
    if (g_cur_blend_en != 0) { glDisable(GL_BLEND); g_cur_blend_en = 0; }
    bind_tex0_cached(tex);
    glUniform1i(u_tex, 0);
    bind_vao_cached(g_vao);
    sync_attr_mask(1u << 0);
    glBindBuffer(GL_ARRAY_BUFFER, g_quad_vbo);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 16, (void *)0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

// ---------------------------------------------------------------------------
// Clear, YUV Blit, Direct Blit & Present
// ---------------------------------------------------------------------------
void gpu_gles_clear(uint8_t *vram, uint32_t vram_size, uint32_t surf_off, uint32_t surf_w,
                    uint32_t surf_h, uint32_t surf_pitch, uint32_t cm, uint32_t clear_val) {
    if (!ensure_egl()) return;
    if (!surf_w || surf_w > 1280) surf_w = 1280;
    if (!surf_h || surf_h > 720) surf_h = 720;
    GLbitfield mask = ((cm & 0xf0) ? GL_COLOR_BUFFER_BIT : 0) | ((cm & 3) ? GL_DEPTH_BUFFER_BIT : 0);
    if (!mask) return;

    FboEntry *f = get_or_create_fbo(vram, vram_size, surf_off, surf_w, surf_h, surf_pitch, !(cm & 0xf0));
    bind_fbo(f);
    if (cm & 0xf0) {
        glClearColor(((clear_val >> 16) & 255) / 255.0f,
                     ((clear_val >> 8) & 255) / 255.0f,
                     (clear_val & 255) / 255.0f,
                     ((clear_val >> 24) & 255) / 255.0f);
    }
    if (cm & 3) {
        apply_depth_write(1);
        glClearDepthf(1.0f);
    }
    glClear(mask);
    {
        static uint32_t clr_keys[16], clr_cnt;
        uint32_t ck = surf_off ^ (cm << 16) ^ surf_w;
        uint32_t j = 0; while (j < clr_cnt && clr_keys[j] != ck) j++;
        if (j == clr_cnt && clr_cnt < 16) {
            clr_keys[clr_cnt++] = ck;
            __android_log_print(4, "CellGPU", "Clear#%u off=0x%x %ux%u cm=0x%x val=0x%08x",
                                clr_cnt, surf_off, surf_w, surf_h, cm, clear_val);
        }
    }
    if (!f->gpu_owned) {
        uint32_t p = surf_pitch ? surf_pitch : surf_w * 4;
        if (vram && surf_off <= vram_size && (uint64_t)surf_h * p <= vram_size - surf_off)
            f->cpu_hash = vram_img_hash(vram + surf_off, surf_w, surf_h, p);
        f->gpu_owned = 1;
    }
}

void gpu_gles_yuv_blit(uint8_t *vram, uint32_t vram_size, uint32_t surf_off,
                       const uint8_t *Y, uint32_t yp, const uint8_t *U, uint32_t up,
                       const uint8_t *V, uint32_t vp) {
    if (!ensure_egl() || !Y || !U || !V) return;
    FboEntry *f = get_or_create_fbo(vram, vram_size, surf_off, 1280, 720, 5120, 0);
    bind_fbo(f);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)yp);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, g_yuv_tex[0]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 640, 480, GL_RED, GL_UNSIGNED_BYTE, Y);

    glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)up);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, g_yuv_tex[1]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 320, 240, GL_RED, GL_UNSIGNED_BYTE, U);

    glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)vp);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, g_yuv_tex[2]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 320, 240, GL_RED, GL_UNSIGNED_BYTE, V);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

    use_prog_cached(g_prog_yuv);
    if (g_cur_depth_en != 0) { glDisable(GL_DEPTH_TEST); g_cur_depth_en = 0; }
    apply_depth_write(0);
    if (g_cur_blend_en != 0) { glDisable(GL_BLEND); g_cur_blend_en = 0; }
    glUniform1i(g_yuv_y, 0);
    glUniform1i(g_yuv_u, 1);
    glUniform1i(g_yuv_v, 2);
    bind_vao_cached(g_vao);
    sync_attr_mask(1u << 0);
    glBindBuffer(GL_ARRAY_BUFFER, g_quad_vbo);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 16, (void *)0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glActiveTexture(GL_TEXTURE0);
    // The YUV planes were bound directly above, bypassing the unit cache.
    g_cur_tex[0] = g_cur_tex[1] = g_cur_tex[2] = ~0u;

    if (!f->gpu_owned && vram && surf_off <= vram_size - 5120u * 720u)
        f->cpu_hash = vram_img_hash(vram + surf_off, 1280, 720, 5120);
    f->gpu_owned = 1;
}

void gpu_gles_blit(uint8_t *vram, uint32_t vram_size, uint32_t dst_off, uint32_t src_off,
                   uint32_t w, uint32_t h) {
    if (!ensure_egl()) return;
    FboEntry *src = find_fbo_by_off(src_off);
    FboEntry *dst = get_or_create_fbo(vram, vram_size, dst_off, w, h, w * 4, 0);

    if (src && src->gpu_owned && src->w == w && src->h == h &&
        (!vram || src_off > vram_size - w * h * 4 ||
         vram_img_hash(vram + src_off, w, h, w * 4) == src->cpu_hash)) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, src->fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst->fbo);
        glBlitFramebuffer(0, 0, (GLint)w, (GLint)h, 0, 0, (GLint)w, (GLint)h,
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, dst->fbo);
        g_bound_fb = dst->fbo;
        g_cur_fbo = dst;
        glViewport(0, 0, w, h);
    } else if (vram && src_off <= vram_size - w * h * 4) {
        uint8_t *tmp = ensure_tex_scratch(w * h * 4);
        if (tmp) {
            argb_to_rgba_rows(tmp, vram + src_off, w, h, w * 4);
            bind_tex0_cached(dst->tex);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
        }
    }
    if (!dst->gpu_owned && vram && dst_off <= vram_size - w * h * 4)
        dst->cpu_hash = vram_img_hash(vram + dst_off, w, h, w * 4);
    dst->gpu_owned = 1;
}

int gpu_gles_present(uint8_t *vram, uint32_t vram_size, uint32_t disp_off, uint32_t w, uint32_t h) {
    if (!ensure_egl() || g_win_surf == EGL_NO_SURFACE) return 0;
    FboEntry *f = find_fbo_by_off(disp_off);
    uint64_t ch = (vram && disp_off <= vram_size - w * h * 4)
                  ? vram_img_hash(vram + disp_off, w, h, w * 4) : 0;

    if (!f || f->w != w || f->h != h || !f->gpu_owned || f->cpu_hash != ch) {
        f = get_or_create_fbo(vram, vram_size, disp_off, w, h, w * 4, 1);
        f->gpu_owned = 0;
        f->cpu_hash = ch;
    }

    if (g_cur_fbo) {
        static const GLenum inv_att = GL_DEPTH_ATTACHMENT;
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &inv_att);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    g_bound_fb = 0;
    g_cur_fbo = 0;
    glViewport(0, 0, g_win_w, g_win_h);
    draw_quad_with_tex(g_prog_present, g_pres_tex, f->tex);
    return eglSwapBuffers(g_dpy, g_win_surf) == EGL_TRUE;
}

// ---------------------------------------------------------------------------
// Texture decoding & GPU LRU cache
// ---------------------------------------------------------------------------
static uint32_t m_morton(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    if (w == h && (w & (w - 1)) == 0) {
        x = (x | (x << 8)) & 0x00FF00FFu; x = (x | (x << 4)) & 0x0F0F0F0Fu;
        x = (x | (x << 2)) & 0x33333333u; x = (x | (x << 1)) & 0x55555555u;
        y = (y | (y << 8)) & 0x00FF00FFu; y = (y | (y << 4)) & 0x0F0F0F0Fu;
        y = (y | (y << 2)) & 0x33333333u; y = (y | (y << 1)) & 0x55555555u;
        return x | (y << 1);
    }
    uint32_t res = 0, bit = 1, xb = 0, yb = 0;
    while ((1u << xb) < w || (1u << yb) < h) {
        if ((1u << xb) < w) { if (x & 1) res |= bit; x >>= 1; bit <<= 1; xb++; }
        if ((1u << yb) < h) { if (y & 1) res |= bit; y >>= 1; bit <<= 1; yb++; }
    }
    return res;
}

static void decode_dxt_block_rgba(const uint8_t *blk, uint32_t base_fmt, uint8_t *dst, uint32_t stride_px) {
    const uint8_t *cblk = base_fmt == 0x86 ? blk : blk + 8;
    uint32_t c0 = cblk[0] | ((uint32_t)cblk[1] << 8);
    uint32_t c1 = cblk[2] | ((uint32_t)cblk[3] << 8);
    uint32_t r0 = ((c0 >> 11) & 31) * 255 / 31, g0 = ((c0 >> 5) & 63) * 255 / 63, b0 = (c0 & 31) * 255 / 31;
    uint32_t r1 = ((c1 >> 11) & 31) * 255 / 31, g1 = ((c1 >> 5) & 63) * 255 / 63, b1 = (c1 & 31) * 255 / 31;
    uint32_t code = cblk[4] | ((uint32_t)cblk[5] << 8) | ((uint32_t)cblk[6] << 16) | ((uint32_t)cblk[7] << 24);
    uint8_t pal[4][4] = {
        {(uint8_t)r0, (uint8_t)g0, (uint8_t)b0, 255},
        {(uint8_t)r1, (uint8_t)g1, (uint8_t)b1, 255},
        {0, 0, 0, 255}, {0, 0, 0, 255}
    };
    if (c0 > c1 || base_fmt != 0x86) {
        pal[2][0] = (uint8_t)((2 * r0 + r1) / 3); pal[2][1] = (uint8_t)((2 * g0 + g1) / 3); pal[2][2] = (uint8_t)((2 * b0 + b1) / 3);
        pal[3][0] = (uint8_t)((r0 + 2 * r1) / 3); pal[3][1] = (uint8_t)((g0 + 2 * g1) / 3); pal[3][2] = (uint8_t)((b0 + 2 * b1) / 3);
    } else {
        pal[2][0] = (uint8_t)((r0 + r1) >> 1); pal[2][1] = (uint8_t)((g0 + g1) >> 1); pal[2][2] = (uint8_t)((b0 + b1) >> 1);
        pal[3][3] = 0;
    }
    uint64_t ab = 0; uint32_t a0 = 0, a1 = 0;
    if (base_fmt == 0x88) {
        a0 = blk[0]; a1 = blk[1];
        for (int k = 0; k < 6; k++) ab |= ((uint64_t)blk[2 + k]) << (8 * k);
    }
    for (uint32_t ly = 0; ly < 4; ly++) {
        uint8_t *row = dst + ly * stride_px * 4;
        for (uint32_t lx = 0; lx < 4; lx++) {
            uint32_t i = (ly << 2) | lx;
            uint32_t idx = (code >> (2 * i)) & 3;
            row[lx * 4 + 0] = pal[idx][0];
            row[lx * 4 + 1] = pal[idx][1];
            row[lx * 4 + 2] = pal[idx][2];
            uint8_t av = pal[idx][3];
            if (base_fmt == 0x87) {
                uint32_t a = blk[i >> 1];
                av = (uint8_t)(((i & 1) ? (a >> 4) : (a & 15)) * 17);
            } else if (base_fmt == 0x88) {
                uint32_t ai = (uint32_t)((ab >> (3 * i)) & 7);
                if (ai == 0) av = (uint8_t)a0;
                else if (ai == 1) av = (uint8_t)a1;
                else if (a0 > a1) av = (uint8_t)(((8 - ai) * a0 + (ai - 1) * a1) / 7);
                else if (ai == 6) av = 0;
                else if (ai == 7) av = 255;
                else av = (uint8_t)(((6 - ai) * a0 + (ai - 1) * a1) / 5);
            }
            row[lx * 4 + 3] = av;
        }
    }
}

static void decode_texture_rgba(const uint8_t *tp, uint32_t tfmt, uint32_t w, uint32_t h,
                                uint32_t pitch, uint8_t *out) {
    uint32_t base_fmt = (tfmt >> 8) & 0x9f, lin = (tfmt >> 13) & 1;
    if (base_fmt == 0x85) {
        if (lin) {
            argb_to_rgba_rows(out, tp, w, h, pitch);
        } else {
            uint32_t *dp = (uint32_t *)out;
            for (uint32_t y = 0; y < h; y++)
                for (uint32_t x = 0; x < w; x++) {
                    uint32_t v; __builtin_memcpy(&v, tp + m_morton(x, y, w, h) * 4, 4);
                    dp[y * w + x] = (v >> 8) | (v << 24);
                }
        }
    } else if (base_fmt == 0x81) {
        uint32_t p = pitch ? pitch : w;
        uint32_t *dp = (uint32_t *)out;
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t x = 0; x < w; x++) {
                uint8_t a = lin ? tp[y * p + x] : tp[m_morton(x, y, w, h)];
                dp[y * w + x] = 0x00ffffffu | ((uint32_t)a << 24);
            }
    } else if (base_fmt == 0x86 || base_fmt == 0x87 || base_fmt == 0x88) {
        uint32_t bsz = base_fmt == 0x86 ? 8 : 16;
        uint32_t bw = (w + 3) >> 2, bh = (h + 3) >> 2;
        uint32_t bp = pitch ? pitch : bw * bsz;
        if ((w & 3) == 0 && (h & 3) == 0) {
            for (uint32_t by = 0; by < bh; by++) {
                for (uint32_t bx = 0; bx < bw; bx++) {
                    const uint8_t *blk = tp + (lin ? (by * bp + bx * bsz) : (m_morton(bx, by, bw, bh) * bsz));
                    decode_dxt_block_rgba(blk, base_fmt, out + (by * 4 * w + bx * 4) * 4, w);
                }
            }
        } else {
            uint8_t blk_px[16 * 4];
            for (uint32_t by = 0; by < bh; by++) {
                for (uint32_t bx = 0; bx < bw; bx++) {
                    const uint8_t *blk = tp + (lin ? (by * bp + bx * bsz) : (m_morton(bx, by, bw, bh) * bsz));
                    decode_dxt_block_rgba(blk, base_fmt, blk_px, 4);
                    for (uint32_t ly = 0; ly < 4 && by * 4 + ly < h; ly++)
                        for (uint32_t lx = 0; lx < 4 && bx * 4 + lx < w; lx++)
                            __builtin_memcpy(out + ((by * 4 + ly) * w + bx * 4 + lx) * 4,
                                             blk_px + (ly * 4 + lx) * 4, 4);
                }
            }
        }
    } else {
        uint32_t *dp = (uint32_t *)out;
        for (uint32_t i = 0; i < w * h; i++) dp[i] = 0xffffffffu;
    }
}

enum { TEX_BUCKETS = 1024, MAX_TEX = TEX_BUCKETS * 2 };
typedef struct {
    uint32_t off, fmt, wh, pitch, bytes;
    uint64_t hash, last_used;
    GLuint tex;
    uint32_t alloc_wh, alloc_fmt;
} TexEntry;
static TexEntry g_texs[MAX_TEX];

static GLuint bind_texture_cached(const GpuGlesDraw *d, int *out_is_fbo) {
    *out_is_fbo = 0;
    uint32_t w = d->tex_wh >> 16, h = d->tex_wh & 0xffff;
    if (!d->tex_ptr || !d->tex_bytes || !w || !h || w > 2048 || h > 2048) return 0;

    if ((d->tex_fmt & 3) != 2) {
        FboEntry *f = find_fbo_by_off(d->tex_off);
        if (f && f->gpu_owned && f->w == w && f->h == h &&
            (!d->vram || d->tex_off > d->vram_size - w * h * 4 ||
             vram_img_hash(d->vram + d->tex_off, w, h, f->w * 4) == f->cpu_hash)) {
            *out_is_fbo = 1;
            g_tex_hits++;
            if (f == g_cur_fbo) {
                if (!g_scratch_fb_tex || g_scratch_fb_w != w || g_scratch_fb_h != h) {
                    if (!g_scratch_fb_tex) glGenTextures(1, &g_scratch_fb_tex);
                    bind_tex0_cached(g_scratch_fb_tex);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)w, (GLsizei)h, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
                    g_scratch_fb_w = w; g_scratch_fb_h = h;
                } else {
                    bind_tex0_cached(g_scratch_fb_tex);
                }
                glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, (GLsizei)w, (GLsizei)h);
                return g_scratch_fb_tex;
            }
            return f->tex;
        }
    }

    uint64_t th = sample_hash_mem(d->tex_ptr, d->tex_bytes);
    uint32_t key_off = (d->tex_fmt & 3) == 2 ? (d->tex_off | 0x80000000u) : (d->tex_off & 0x7fffffffu);
    uint32_t bkt = ((key_off >> 4) ^ (key_off >> 13) ^ d->tex_wh) & (TEX_BUCKETS - 1u);
    TexEntry *b = &g_texs[bkt * 2u], *slot = 0;
    for (int i = 0; i < 2; i++) {
        TexEntry *e = &b[i];
        if (e->tex && e->off == key_off && e->wh == d->tex_wh && e->fmt == d->tex_fmt && e->pitch == d->tex_pitch) {
            e->last_used = ++g_frame_seq;
            if (e->hash == th && e->bytes == d->tex_bytes) {
                g_tex_hits++;
                return e->tex;
            }
            slot = e;
            break;
        }
    }
    if (!slot) slot = (!b[0].tex) ? &b[0] : (!b[1].tex) ? &b[1] : (b[0].last_used <= b[1].last_used ? &b[0] : &b[1]);
    if (!slot->tex) {
        glGenTextures(1, &slot->tex);
        bind_tex0_cached(slot->tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    } else {
        bind_tex0_cached(slot->tex);
    }

    uint8_t *tmp = ensure_tex_scratch(w * h * 4);
    if (!tmp) return 0;
    decode_texture_rgba(d->tex_ptr, d->tex_fmt, w, h, d->tex_pitch, tmp);

    int use_mip = (w >= 16 && h >= 16 && ((d->tex_fmt >> 8) & 0x9f) != 0x81);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                    use_mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);

    if (slot->alloc_wh == d->tex_wh && slot->alloc_fmt == (d->tex_fmt & 0xffff)) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
    } else {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)w, (GLsizei)h, 0, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
        slot->alloc_wh = d->tex_wh;
        slot->alloc_fmt = d->tex_fmt & 0xffff;
    }
    if (use_mip) glGenerateMipmap(GL_TEXTURE_2D);

    slot->off = key_off;
    slot->fmt = d->tex_fmt;
    slot->wh = d->tex_wh;
    slot->pitch = d->tex_pitch;
    slot->bytes = d->tex_bytes;
    slot->hash = th;
    slot->last_used = ++g_frame_seq;
    return slot->tex;
}

// ---------------------------------------------------------------------------
// NV40 Vertex Program -> GLSL ES 3.00 Dynamic Compiler & Cache
// ---------------------------------------------------------------------------
enum { MAX_VP_PROGS = 64 };
typedef struct {
    uint64_t hash;
    uint32_t insns;
    GLuint prog;
    GLint u_tex, u_hastex, u_aop, u_aref, u_modalpha;
    uint32_t used_in;
    ProgUniformCache uc;
} VpCacheEntry;

static VpCacheEntry g_vp_cache[MAX_VP_PROGS];
static char g_glsl_src[64 * 1024];

static void sb_swizzle(Sb *s, uint32_t swz) {
    static const char xyzw[5] = "xyzw";
    uint32_t a = (swz >> 6) & 3, b = (swz >> 4) & 3, c = (swz >> 2) & 3, d = swz & 3;
    if (a == 0 && b == 1 && c == 2 && d == 3) return;
    sb_c(s, '.'); sb_c(s, xyzw[a]); sb_c(s, xyzw[b]); sb_c(s, xyzw[c]); sb_c(s, xyzw[d]);
}

static void sb_mask(Sb *s, uint32_t m) {
    static const char xyzw[5] = "xyzw";
    sb_c(s, '.');
    for (int k = 0; k < 4; k++) if (m & (8u >> k)) sb_c(s, xyzw[k]);
}

static void sb_src(Sb *s, uint32_t enc, uint32_t iidx, uint32_t cidx, int rel,
                   uint32_t rel_idx, int abs_f) {
    uint32_t typ = enc & 3, reg = (enc >> 2) & 0x3f, swz = (enc >> 8) & 0xff, neg = (enc >> 16) & 1;
    if (neg) sb_s(s, "(-(");
    if (abs_f) sb_s(s, "abs(");
    if (typ == 1) { sb_c(s, 'r'); sb_u(s, reg & 31); sb_swizzle(s, swz); }
    else if (typ == 2) { sb_s(s, "vin"); sb_u(s, iidx & 15); sb_swizzle(s, swz); }
    else if (typ == 3) {
        if (rel) { sb_s(s, "kc"); sb_u(s, rel_idx); }
        else { sb_s(s, "c["); sb_u(s, cidx < 468 ? cidx : 0); sb_c(s, ']'); }
        sb_swizzle(s, swz);
    } else {
        sb_s(s, "vec4(0.0)");
    }
    if (abs_f) sb_c(s, ')');
    if (neg) sb_s(s, "))");
}

static void sb_write_target(Sb *s, const char *dst_prefix, uint32_t dst_idx, const char *rhs,
                            uint32_t mask, int pred, uint32_t comp, uint32_t cc_reg, uint32_t w0) {
    static const char xyzw[5] = "xyzw";
    if (!mask) return;
    if (!pred) {
        sb_s(s, "    "); sb_s(s, dst_prefix); sb_u(s, dst_idx); sb_mask(s, mask);
        sb_s(s, " = "); sb_s(s, rhs); sb_mask(s, mask); sb_s(s, ";\n");
    } else {
        for (int k = 0; k < 4; k++) {
            if (!(mask & (8u >> k))) continue;
            uint32_t sw = (w0 >> (8 - 2 * k)) & 3;
            sb_s(s, "    if (vp_pred(cc"); sb_u(s, cc_reg); sb_c(s, '.'); sb_c(s, xyzw[sw]);
            sb_s(s, ", "); sb_u(s, comp); sb_s(s, ")) ");
            sb_s(s, dst_prefix); sb_u(s, dst_idx); sb_c(s, '.'); sb_c(s, xyzw[k]);
            sb_s(s, " = "); sb_s(s, rhs); sb_c(s, '.'); sb_c(s, xyzw[k]); sb_s(s, ";\n");
        }
    }
}

static VpCacheEntry *get_vp_program(const uint32_t *vp_prog, uint32_t vp_start, uint32_t vp_gen) {
    static VpCacheEntry *fast_slot[4];
    static uint32_t fast_gen;
    if (vp_gen != fast_gen) {
        fast_slot[0] = fast_slot[1] = fast_slot[2] = fast_slot[3] = 0;
        fast_gen = vp_gen;
    }
    if ((vp_start & 127u) == 0 && vp_start < 512u && fast_slot[vp_start >> 7])
        return fast_slot[vp_start >> 7];

    uint64_t h = 14695981039346656037ULL;
    uint32_t insns = 0;
    for (uint32_t step = 0, vpc = vp_start; step < 128 && vpc < 512; step++, vpc++) {
        const uint32_t *q = vp_prog + vpc * 4;
        if (!(q[0] | q[1] | q[2] | q[3])) break;
        for (int w = 0; w < 4; w++) h = (h ^ q[w]) * 1099511628211ULL;
        insns++;
        if (q[3] & 1) break;
    }
    if (!insns) return 0;

    int free_slot = -1;
    for (int i = 0; i < MAX_VP_PROGS; i++) {
        if (g_vp_cache[i].prog && g_vp_cache[i].hash == h && g_vp_cache[i].insns == insns) {
            if ((vp_start & 127u) == 0 && vp_start < 512u) fast_slot[vp_start >> 7] = &g_vp_cache[i];
            return &g_vp_cache[i];
        }
        if (!g_vp_cache[i].prog && free_slot < 0) free_slot = i;
    }
    if (free_slot < 0) free_slot = (int)(g_shaders % MAX_VP_PROGS);

    uint32_t used_in = 0, used_vr = 0, used_vo = (1u << 0) | (1u << 1) | (1u << 7);
    uint32_t used_a0 = 0, used_cc = 0, uses_dph = 0, uses_sop = 0;
    for (uint32_t step = 0, vpc = vp_start; step < insns; step++, vpc++) {
        const uint32_t *q = vp_prog + vpc * 4;
        uint32_t w0 = q[0], w1 = q[1], w2 = q[2], w3 = q[3];
        uint32_t vop = (w1 >> 22) & 31, sop = w1 >> 27, iidx = (w1 >> 8) & 15;
        uint32_t srcs[3] = {((w1 & 0xff) << 9) | (w2 >> 23), (w2 >> 6) & 0x1ffff, ((w2 & 0x3f) << 11) | (w3 >> 21)};
        if (w0 & (1u << 13)) used_cc |= 1u << ((w0 >> 25) & 1);
        if (w3 & 2) used_a0 |= 1u << ((w0 >> 24) & 1);
        if (vop == 6) uses_dph = 1;
        if (sop) uses_sop = 1;
        for (int j = 0; j < 3; j++) {
            int active = (vop && (j == 0 || (j == 1 && (vop == 2 || (vop >= 4 && vop <= 12))) ||
                                  (j == 2 && (vop == 3 || vop == 4)))) || (sop && j == 2);
            if (!active) continue;
            uint32_t typ = srcs[j] & 3, reg = (srcs[j] >> 2) & 0x3f;
            if (typ == 1) used_vr |= 1u << (reg & 31);
            else if (typ == 2) used_in |= 1u << iidx;
        }
        if (vop == 13) used_a0 |= 1u << ((w0 >> 15) & 1);
        if (vop && vop != 13) {
            uint32_t vdst = (w0 >> 15) & 0x3f, oreg = (w3 >> 2) & 31;
            if (w0 & (1u << 14)) used_cc |= 1u << ((w0 >> 25) & 1);
            if (vdst < 32) used_vr |= 1u << vdst;
            if (oreg < 16 && (w0 & (1u << 30))) used_vo |= 1u << oreg;
        }
        if (sop) {
            uint32_t sdst = (w3 >> 7) & 0x3f, oreg = (w3 >> 2) & 31;
            if (w0 & (1u << 29)) used_cc |= 1u << ((w0 >> 25) & 1);
            if (sdst < 32) used_vr |= 1u << sdst;
            if (oreg < 16 && !(w0 & (1u << 30))) used_vo |= 1u << oreg;
        }
    }

    Sb sb = {g_glsl_src, 0, sizeof(g_glsl_src)};
    sb_s(&sb, "#version 300 es\nprecision highp float;\nprecision highp int;\n");
    for (uint32_t i = 0; i < 16; i++)
        if (used_in & (1u << i)) { sb_s(&sb, "layout(location="); sb_u(&sb, i); sb_s(&sb, ") in vec4 vin"); sb_u(&sb, i); sb_s(&sb, ";\n"); }
    sb_s(&sb, "layout(std140) uniform VPConst { vec4 c[468]; };\nout vec4 vCol;\nout vec2 vUV;\n");
    if (used_cc)
        sb_s(&sb, "bool vp_pred(float v, int m) { int b = v < 0.0 ? 1 : (v == 0.0 ? 2 : 4); return (m & b) != 0; }\n");
    sb_s(&sb, "void main() {\n");
    for (uint32_t i = 0; i < 32; i++)
        if (used_vr & (1u << i)) { sb_s(&sb, "    vec4 r"); sb_u(&sb, i); sb_s(&sb, " = vec4(0.0);\n"); }
    for (uint32_t i = 0; i < 16; i++)
        if (used_vo & (1u << i)) {
            sb_s(&sb, "    vec4 vo"); sb_u(&sb, i);
            sb_s(&sb, i == 0 ? " = vec4(0.0,0.0,0.0,1.0);\n" : i == 1 ? " = vec4(1.0);\n" : " = vec4(0.0);\n");
        }
    for (uint32_t i = 0; i < 2; i++) {
        if (used_a0 & (1u << i)) { sb_s(&sb, "    ivec4 a0_"); sb_u(&sb, i); sb_s(&sb, " = ivec4(0);\n"); }
        if (used_cc & (1u << i)) { sb_s(&sb, "    vec4 cc"); sb_u(&sb, i); sb_s(&sb, " = vec4(0.0);\n"); }
    }
    sb_s(&sb, "    vec4 vout = vec4(0.0), sr = vec4(0.0);\n");
    if (used_a0 || uses_dph) sb_s(&sb, "    vec4 va = vec4(0.0), vb = vec4(0.0);\n");
    if (uses_sop) sb_s(&sb, "    vec4 vc = vec4(0.0);\n");

    for (uint32_t step = 0, vpc = vp_start; step < insns; step++, vpc++) {
        const uint32_t *q = vp_prog + vpc * 4;
        uint32_t w0 = q[0], w1 = q[1], w2 = q[2], w3 = q[3];
        uint32_t vop = (w1 >> 22) & 31, sop = w1 >> 27;
        uint32_t cidx = (w1 >> 12) & 0x3ff, iidx = (w1 >> 8) & 15;
        uint32_t s0 = ((w1 & 0xff) << 9) | (w2 >> 23);
        uint32_t s1 = (w2 >> 6) & 0x1ffff;
        uint32_t s2 = ((w2 & 0x3f) << 11) | (w3 >> 21);
        int abs0 = (w0 >> 21) & 1, abs1 = (w0 >> 22) & 1, abs2 = (w0 >> 23) & 1;
        int rel = (w3 & 2) != 0;
        uint32_t ar = (w0 >> 24) & 1, acomp = w0 & 3;
        uint32_t cc_reg = (w0 >> 25) & 1;
        int pred = (w0 & (1u << 13)) != 0;
        uint32_t comp = (w0 >> 10) & 7;

        if (rel) {
            static const char xyzw[5] = "xyzw";
            sb_s(&sb, "    int ci"); sb_u(&sb, step); sb_s(&sb, " = "); sb_u(&sb, cidx);
            sb_s(&sb, " + a0_"); sb_u(&sb, ar); sb_c(&sb, '.'); sb_c(&sb, xyzw[acomp]); sb_s(&sb, ";\n");
            sb_s(&sb, "    vec4 kc"); sb_u(&sb, step);
            sb_s(&sb, " = c[(ci"); sb_u(&sb, step); sb_s(&sb, " >= 0 && ci"); sb_u(&sb, step);
            sb_s(&sb, " < 468) ? ci"); sb_u(&sb, step); sb_s(&sb, " : 0];\n");
        }
        if (vop) {
            if (vop == 13) {
                static const char xyzw[5] = "xyzw";
                sb_s(&sb, "    va = "); sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_s(&sb, ";\n");
                uint32_t wm = (w3 >> 13) & 15, trg = (w0 >> 15) & 1;
                for (int k = 0; k < 4; k++) {
                    if (!(wm & (8u >> k))) continue;
                    sb_s(&sb, "    ");
                    if (pred) {
                        uint32_t sw = (w0 >> (8 - 2 * k)) & 3;
                        sb_s(&sb, "if (vp_pred(cc"); sb_u(&sb, cc_reg); sb_c(&sb, '.'); sb_c(&sb, xyzw[sw]);
                        sb_s(&sb, ", "); sb_u(&sb, comp); sb_s(&sb, ")) ");
                    }
                    sb_s(&sb, "a0_"); sb_u(&sb, trg); sb_c(&sb, '.'); sb_c(&sb, xyzw[k]);
                    sb_s(&sb, " = int(floor(va."); sb_c(&sb, xyzw[k]); sb_s(&sb, "));\n");
                }
            } else if (vop == 6) {
                sb_s(&sb, "    va = "); sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_s(&sb, ";\n");
                sb_s(&sb, "    vb = "); sb_src(&sb, s1, iidx, cidx, rel, step, abs1); sb_s(&sb, ";\n");
                sb_s(&sb, "    vout = vec4(dot(va.xyz, vb.xyz) + vb.w);\n");
            } else {
                sb_s(&sb, "    vout = ");
                switch (vop) {
                case 1: sb_src(&sb, s0, iidx, cidx, rel, step, abs0); break;
                case 2: sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_s(&sb, " * "); sb_src(&sb, s1, iidx, cidx, rel, step, abs1); break;
                case 3: sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_s(&sb, " + "); sb_src(&sb, s2, iidx, cidx, rel, step, abs2); break;
                case 4: sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_s(&sb, " * "); sb_src(&sb, s1, iidx, cidx, rel, step, abs1); sb_s(&sb, " + "); sb_src(&sb, s2, iidx, cidx, rel, step, abs2); break;
                case 5: sb_s(&sb, "vec4(dot(("); sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_s(&sb, ").xyz, ("); sb_src(&sb, s1, iidx, cidx, rel, step, abs1); sb_s(&sb, ").xyz))"); break;
                case 7: sb_s(&sb, "vec4(dot("); sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_s(&sb, ", "); sb_src(&sb, s1, iidx, cidx, rel, step, abs1); sb_s(&sb, "))"); break;
                case 9: sb_s(&sb, "min("); sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_s(&sb, ", "); sb_src(&sb, s1, iidx, cidx, rel, step, abs1); sb_c(&sb, ')'); break;
                case 10: sb_s(&sb, "max("); sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_s(&sb, ", "); sb_src(&sb, s1, iidx, cidx, rel, step, abs1); sb_c(&sb, ')'); break;
                case 11: sb_s(&sb, "vec4(lessThan("); sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_s(&sb, ", "); sb_src(&sb, s1, iidx, cidx, rel, step, abs1); sb_s(&sb, "))"); break;
                case 12: sb_s(&sb, "vec4(greaterThanEqual("); sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_s(&sb, ", "); sb_src(&sb, s1, iidx, cidx, rel, step, abs1); sb_s(&sb, "))"); break;
                case 14: sb_s(&sb, "fract("); sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_c(&sb, ')'); break;
                case 15: sb_s(&sb, "floor("); sb_src(&sb, s0, iidx, cidx, rel, step, abs0); sb_c(&sb, ')'); break;
                default:
                    if (vop < 64 && !(g_warn_vop_mask & (1ULL << vop))) {
                        g_warn_vop_mask |= 1ULL << vop;
                        __android_log_print(5, "CellGPU", "Unhandled VP vop=%u", vop);
                    }
                    sb_s(&sb, "vec4(0.0)");
                    break;
                }
                sb_s(&sb, ";\n");
            }
        }
        if (sop) {
            sb_s(&sb, "    vc = "); sb_src(&sb, s2, iidx, cidx, rel, step, abs2); sb_s(&sb, ";\n");
            if (sop == 1) sb_s(&sb, "    sr = vec4(vc.x);\n");
            else if (sop == 2 || sop == 3) sb_s(&sb, "    sr = vec4(vc.x != 0.0 ? 1.0 / vc.x : 0.0);\n");
            else if (sop == 4) sb_s(&sb, "    sr = vec4(vc.x > 0.0 ? inversesqrt(vc.x) : 0.0);\n");
            else if (sop == 13) sb_s(&sb, "    sr = vec4(vc.x > 0.0 ? log2(vc.x) : -128.0);\n");
            else if (sop == 14) sb_s(&sb, "    sr = vec4(exp2(clamp(vc.x, -126.0, 126.0)));\n");
            else if (sop == 15) sb_s(&sb, "    sr = vec4(sin(vc.x));\n");
            else if (sop == 16) sb_s(&sb, "    sr = vec4(cos(vc.x));\n");
            else {
                if (sop < 64 && !(g_warn_sop_mask & (1ULL << sop))) {
                    g_warn_sop_mask |= 1ULL << sop;
                    __android_log_print(5, "CellGPU", "Unhandled VP sop=%u", sop);
                }
                sb_s(&sb, "    sr = vec4(0.0);\n");
            }
        }
        if (vop && vop != 13) {
            uint32_t vdst = (w0 >> 15) & 0x3f, wm = (w3 >> 13) & 15, oreg = (w3 >> 2) & 31;
            if (w0 & (1u << 14)) sb_write_target(&sb, "cc", cc_reg, "vout", wm, pred, comp, cc_reg, w0);
            if (vdst < 32) sb_write_target(&sb, "r", vdst, "vout", wm, pred, comp, cc_reg, w0);
            if (oreg < 16 && (w0 & (1u << 30))) sb_write_target(&sb, "vo", oreg, "vout", wm, pred, comp, cc_reg, w0);
        }
        if (sop) {
            uint32_t sdst = (w3 >> 7) & 0x3f, sm = (w3 >> 17) & 15, oreg = (w3 >> 2) & 31;
            if (w0 & (1u << 29)) sb_write_target(&sb, "cc", cc_reg, "sr", sm, pred, comp, cc_reg, w0);
            if (sdst < 32) sb_write_target(&sb, "r", sdst, "sr", sm, pred, comp, cc_reg, w0);
            if (oreg < 16 && !(w0 & (1u << 30))) sb_write_target(&sb, "vo", oreg, "sr", sm, pred, comp, cc_reg, w0);
        }
    }

    sb_s(&sb, "    gl_Position = vec4(vo0.x, -vo0.y, 2.0 * vo0.z - vo0.w, vo0.w);\n");
    sb_s(&sb, "    vCol = clamp(vo1, 0.0, 1.0);\n");
    sb_s(&sb, "    vUV = vo7.xy;\n}\n");

    GLuint p = link_program(g_glsl_src, COMMON_FS);
    if (!p) return 0;

    VpCacheEntry *e = &g_vp_cache[free_slot];
    if (e->prog) glDeleteProgram(e->prog);
    GLuint blk = glGetUniformBlockIndex(p, "VPConst");
    if (blk != GL_INVALID_INDEX) glUniformBlockBinding(p, blk, 0);
    e->hash = h;
    e->insns = insns;
    e->prog = p;
    e->used_in = used_in;
    e->u_tex = glGetUniformLocation(p, "uTex");
    e->u_hastex = glGetUniformLocation(p, "uHasTex");
    e->u_aop = glGetUniformLocation(p, "uAlphaOp");
    e->u_aref = glGetUniformLocation(p, "uAlphaRef");
    e->u_modalpha = glGetUniformLocation(p, "uModAlpha");
    e->uc = (ProgUniformCache){0};
    g_shaders++;
    if (g_shaders <= 24 && (g_shaders <= 8 || insns <= 40)) {
        __android_log_print(4, "CellGPU", "VP#%u start=%u insns=%u used_in=0x%x", g_shaders, vp_start, insns, used_in);
        for (uint32_t i = 0; i < insns; i++) {
            const uint32_t *q = vp_prog + (vp_start + i) * 4;
            __android_log_print(4, "CellGPU", "  VP#%u[%2u] %08x %08x %08x %08x (v=%u s=%u i=%u c=%u)",
                                g_shaders, i, q[0], q[1], q[2], q[3],
                                (q[1] >> 22) & 31, q[1] >> 27, (q[1] >> 8) & 15, (q[1] >> 12) & 0x3ff);
        }
    }
    return e;
}

// ---------------------------------------------------------------------------
// VBO / IBO Caches & Streaming Staging
// ---------------------------------------------------------------------------
typedef struct {
    uint8_t attr, tf, sz, stride;
    uint16_t dst_off, pad;
    GLenum gl_type;
    GLboolean gl_norm;
} PackAttr;

enum { CACHE_BUCKETS = 2048, MAX_VBOS = CACHE_BUCKETS * 4, MAX_IBOS = CACHE_BUCKETS * 4 };
typedef struct {
    uint32_t voff0, min_i, span, attr_mask;
    uint64_t vfmt_hash, data_hash, last_used;
    GLuint buf, vao, vao_ibo;
    uint64_t vao_vfmt;
    uint32_t vao_mask, cap;
    float pminx, pmaxx, pminy, pmaxy;
} VboEntry;

typedef struct {
    uint32_t idx_off, idx_dma, first, count, prim_mode;
    uint64_t raw_hash, last_used;
    GLuint buf;
    GLenum gl_prim, idx_type;
    uint32_t gl_count, min_i, max_i, cap;
    uint8_t sparse;
} IboEntry;

static VboEntry g_vbos[MAX_VBOS];
static IboEntry g_ibos[MAX_IBOS];
static uint8_t *g_vert_scratch, *g_idx_scratch;
static uint32_t g_vert_cap, g_idx_cap;
static uint32_t *g_ridx_scratch;
static uint32_t g_ridx_cap;

static uint8_t *ensure_buf(uint8_t **ptr, uint32_t *cap, uint32_t need) {
    if (need <= *cap) return *ptr;
    uint32_t nc = need + (need >> 1) + 4096;
    uint8_t *nb = (uint8_t *)malloc(nc);
    if (!nb) return 0;
    if (*ptr) free(*ptr);
    *ptr = nb; *cap = nc;
    return nb;
}

static const uint8_t *resolve_attr_span(const GpuGlesDraw *d, uint32_t off, uint32_t min_i,
                                        uint32_t max_i, uint32_t stride) {
    uint32_t span = (max_i - min_i) * stride + 16;
    if (off & 0x80000000u)
        return d->io_ptr((off & 0x7fffffffu) + min_i * stride, span);
    if (off + (uint64_t)max_i * stride <= d->vram_size - 16)
        return d->vram + off + min_i * stride;
    return 0;
}

static uint32_t stream_upload(GLenum target, GLuint buf, uint32_t cap, uint32_t *pos,
                              const void *data, uint32_t bytes) {
    if (bytes > cap) return ~0u;
    bind_vao_cached(g_vao);
    uint32_t p = (*pos + 15u) & ~15u;
    glBindBuffer(target, buf);
    if (p + bytes > cap) {
        glBufferData(target, cap, 0, GL_STREAM_DRAW);
        p = 0;
    }
    void *dst = glMapBufferRange(target, (GLintptr)p, (GLsizeiptr)bytes,
                                 GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    if (dst) {
        __builtin_memcpy(dst, data, bytes);
        glUnmapBuffer(target);
    } else {
        glBufferSubData(target, p, bytes, data);
    }
    *pos = p + bytes;
    return p;
}

static void convert_attr_elem(uint8_t *dst, const uint8_t *src, const PackAttr *pa) {
    if (pa->tf == 2) {
        for (uint32_t k = 0; k < pa->sz; k++) {
            uint32_t u = ((uint32_t)src[4 * k] << 24) | ((uint32_t)src[4 * k + 1] << 16) |
                         ((uint32_t)src[4 * k + 2] << 8) | src[4 * k + 3];
            __builtin_memcpy(dst + 4 * k, &u, 4);
        }
    } else if (pa->tf == 1 || pa->tf == 3 || pa->tf == 5) {
        for (uint32_t k = 0; k < pa->sz; k++) {
            uint16_t u = (uint16_t)(((uint16_t)src[2 * k] << 8) | src[2 * k + 1]);
            __builtin_memcpy(dst + 2 * k, &u, 2);
        }
    } else {
        for (uint32_t k = 0; k < pa->sz; k++) dst[k] = src[k];
        if (pa->attr == 3) {
            for (uint32_t k = pa->sz; k < 4; k++) dst[k] = 255;
        }
    }
}

void gpu_gles_draw(const GpuGlesDraw *d) {
    if (!ensure_egl() || d->count < 3 || d->count > 2047u * 256u) return;
    if (d->prim_mode < 5 || d->prim_mode > 8) return;
    uint64_t t0 = now_ns();
    if (d->is3d) g_c_3d++; else g_c_2d++;
    uint32_t surf_w = d->surf_w ? (d->surf_w > 1280 ? 1280 : d->surf_w) : 1280;
    uint32_t surf_h = d->surf_h ? (d->surf_h > 720 ? 720 : d->surf_h) : 720;

    FboEntry *fbo = get_or_create_fbo(d->vram, d->vram_size, d->surf_off, surf_w, surf_h, d->surf_pitch, 1);
    bind_fbo(fbo);
    apply_gl_state(d);
    uint64_t t1 = now_ns(); g_ns_fbo += t1 - t0;

    int use_vp = 0;
    VpCacheEntry *vp = 0;
    if (d->is3d &&
        (d->vp_prog[d->vp_start * 4 + 0] | d->vp_prog[d->vp_start * 4 + 1] |
         d->vp_prog[d->vp_start * 4 + 2] | d->vp_prog[d->vp_start * 4 + 3])) {
        vp = get_vp_program(d->vp_prog, d->vp_start, d->vp_gen);
        use_vp = (vp != 0);
    }

    // Sync vp_const UBO when needed
    if (d->is3d) {
        uint32_t lo = *d->vp_dirty_lo, hi = *d->vp_dirty_hi;
        if (!g_vp_const_valid) {
            glBindBuffer(GL_UNIFORM_BUFFER, g_vp_ubo);
            glBufferSubData(GL_UNIFORM_BUFFER, 0, 468u * 16u, d->vp_const);
            g_vp_const_valid = 1;
            *d->vp_dirty_lo = 468; *d->vp_dirty_hi = 0;
        } else if (lo <= hi && hi < 468) {
            glBindBuffer(GL_UNIFORM_BUFFER, g_vp_ubo);
            glBufferSubData(GL_UNIFORM_BUFFER, (GLintptr)(lo * 16u), (GLsizeiptr)((hi - lo + 1u) * 16u), d->vp_const + lo * 4u);
            *d->vp_dirty_lo = 468; *d->vp_dirty_hi = 0;
        }
    }
    uint64_t t2 = now_ns(); g_ns_vp += t2 - t1;

    // Determine attribute layout
    uint32_t want_mask = use_vp ? vp->used_in : ((1u << 0) | (1u << 3) | (1u << 8));
    PackAttr attrs[16];
    uint32_t nattrs = 0, active_mask = 0, stride_bytes = 0;
    uint64_t vfmt_hash = 14695981039346656037ULL;
    for (uint32_t k = 0; k < 16; k++) {
        if (!(want_mask & (1u << k))) continue;
        uint32_t fmt = d->vfmt[k], tf = fmt & 15, sz = (fmt >> 4) & 15, st = (fmt >> 8) & 255;
        if (!sz || !st) continue;
        if (sz > 4) sz = 4;
        PackAttr pa = {0};
        pa.attr = (uint8_t)k; pa.tf = (uint8_t)tf; pa.sz = (uint8_t)sz; pa.stride = (uint8_t)st;
        uint32_t sz_out = 0;
        if (tf == 1) { pa.gl_type = GL_SHORT; pa.gl_norm = GL_TRUE; sz_out = (sz * 2 + 3) & ~3u; }
        else if (tf == 2) { pa.gl_type = GL_FLOAT; pa.gl_norm = GL_FALSE; sz_out = sz * 4; }
        else if (tf == 3) { pa.gl_type = GL_HALF_FLOAT; pa.gl_norm = GL_FALSE; sz_out = (sz * 2 + 3) & ~3u; }
        else if (tf == 4) { pa.gl_type = GL_UNSIGNED_BYTE; pa.gl_norm = GL_TRUE; sz_out = 4; }
        else if (tf == 5) { pa.gl_type = GL_SHORT; pa.gl_norm = GL_FALSE; sz_out = (sz * 2 + 3) & ~3u; }
        else if (tf == 6 || tf == 7) { pa.gl_type = GL_UNSIGNED_BYTE; pa.gl_norm = GL_FALSE; sz_out = 4; }
        else continue;
        pa.dst_off = (uint16_t)stride_bytes;
        stride_bytes += sz_out;
        attrs[nattrs++] = pa;
        active_mask |= 1u << k;
        vfmt_hash = (vfmt_hash ^ fmt ^ ((uint64_t)d->voff[k] << 32)) * 1099511628211ULL;
    }
    if (!nattrs || !(active_mask & 1u)) return;

    // Resolve indices & sparse check
    int use_cache = (d->is3d || d->indexed);
    GLenum gl_prim = d->prim_mode == 6 ? GL_TRIANGLE_STRIP : d->prim_mode == 7 ? GL_TRIANGLE_FAN : GL_TRIANGLES;
    uint32_t gl_count = d->prim_mode == 8 ? (d->count / 4) * 6 : d->count;
    if (!gl_count) return;

    GLuint ibo_id = 0;
    uint32_t ibo_off = 0, min_i = 0, max_i = 0;
    GLenum idx_type = GL_UNSIGNED_SHORT;
    int sparse = 0, need_ibo = (d->indexed || d->prim_mode == 8);
    uint32_t *ridx = 0;

    if (d->indexed) {
        uint32_t is16 = (d->idx_dma >> 4) & 1, esz = is16 ? 2u : 4u;
        const uint8_t *ip = (d->idx_dma & 1)
            ? d->io_ptr(d->idx_off + d->first * esz, d->count * esz)
            : ((d->idx_off + (uint64_t)(d->first + d->count) * esz <= d->vram_size)
               ? d->vram + d->idx_off + d->first * esz : 0);
        IboEntry *ic = 0;
        uint64_t rih = ip ? sample_hash_mem(ip, d->count * esz) : 0;
        uint32_t ibkt = (uint32_t)(((d->idx_off >> 4) ^ (d->first * 2654435761u) ^ d->count ^ (d->prim_mode << 16)) & (CACHE_BUCKETS - 1u));
        IboEntry *ib0 = &g_ibos[ibkt * 4u];
        if (use_cache && ip) {
            for (int i = 0; i < 4; i++) {
                IboEntry *e = &ib0[i];
                if (e->buf && e->idx_off == d->idx_off && e->idx_dma == d->idx_dma &&
                    e->first == d->first && e->count == d->count && e->prim_mode == d->prim_mode &&
                    e->raw_hash == rih) {
                    e->last_used = ++g_frame_seq;
                    ic = e; break;
                }
            }
        }
        if (ic) {
            ibo_id = ic->buf;
            gl_count = ic->gl_count; gl_prim = ic->gl_prim; idx_type = ic->idx_type;
            min_i = ic->min_i; max_i = ic->max_i; sparse = ic->sparse;
        } else {
            ridx = (uint32_t *)ensure_buf((uint8_t **)&g_ridx_scratch, &g_ridx_cap, d->count * 4);
            if (!ridx) return;
            min_i = ~0u; max_i = 0;
            if (ip) {
                if (is16) {
                    for (uint32_t i = 0; i < d->count; i++) {
                        uint32_t v = ((uint32_t)ip[2 * i] << 8) | ip[2 * i + 1];
                        ridx[i] = v; if (v < min_i) min_i = v; if (v > max_i) max_i = v;
                    }
                } else {
                    for (uint32_t i = 0; i < d->count; i++) {
                        uint32_t v = ((uint32_t)ip[4 * i] << 24) | ((uint32_t)ip[4 * i + 1] << 16) |
                                     ((uint32_t)ip[4 * i + 2] << 8) | ip[4 * i + 3];
                        ridx[i] = v; if (v < min_i) min_i = v; if (v > max_i) max_i = v;
                    }
                }
            } else {
                for (uint32_t i = 0; i < d->count; i++) {
                    uint32_t v = d->vidx_slow(d->first + i, 1);
                    ridx[i] = v; if (v < min_i) min_i = v; if (v > max_i) max_i = v;
                }
            }
            uint32_t span = (max_i >= min_i) ? (max_i - min_i + 1u) : ~0u;
            sparse = (max_i < min_i || span > 16384u || (span > d->count * 12u + 512u && span > 2048u));
            need_ibo = (!sparse || d->prim_mode == 8);
            if (need_ibo) {
                int use_u32 = (sparse && d->count > 65535u);
                idx_type = use_u32 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
                uint32_t ibytes = gl_count * (use_u32 ? 4u : 2u);
                uint8_t *ibuf = ensure_buf(&g_idx_scratch, &g_idx_cap, ibytes);
                if (!ibuf) return;
                if (sparse) { // prim_mode == 8 sequential quads
                    if (use_u32) {
                        uint32_t *o = (uint32_t *)ibuf;
                        for (uint32_t q = 0; q + 3 < d->count; q += 4, o += 6) {
                            o[0] = q; o[1] = q + 1; o[2] = q + 2; o[3] = q; o[4] = q + 2; o[5] = q + 3;
                        }
                    } else {
                        uint16_t *o = (uint16_t *)ibuf;
                        for (uint32_t q = 0; q + 3 < d->count; q += 4, o += 6) {
                            o[0] = (uint16_t)q; o[1] = (uint16_t)(q + 1); o[2] = (uint16_t)(q + 2);
                            o[3] = (uint16_t)q; o[4] = (uint16_t)(q + 2); o[5] = (uint16_t)(q + 3);
                        }
                    }
                } else {
                    uint16_t *o = (uint16_t *)ibuf;
                    if (d->prim_mode == 8) {
                        for (uint32_t q = 0; q + 3 < d->count; q += 4, o += 6) {
                            uint16_t i0 = (uint16_t)(ridx[q] - min_i), i1 = (uint16_t)(ridx[q + 1] - min_i);
                            uint16_t i2 = (uint16_t)(ridx[q + 2] - min_i), i3 = (uint16_t)(ridx[q + 3] - min_i);
                            o[0] = i0; o[1] = i1; o[2] = i2; o[3] = i0; o[4] = i2; o[5] = i3;
                        }
                    } else {
                        for (uint32_t i = 0; i < d->count; i++) o[i] = (uint16_t)(ridx[i] - min_i);
                    }
                }
                if (use_cache && ip && !sparse) {
                    IboEntry *lru = &ib0[0];
                    for (int i = 0; i < 4; i++) {
                        if (!ib0[i].buf) { lru = &ib0[i]; break; }
                        if (ib0[i].last_used < lru->last_used) lru = &ib0[i];
                    }
                    if (!lru->buf) glGenBuffers(1, &lru->buf);
                    bind_vao_cached(g_vao);
                    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, lru->buf);
                    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)ibytes, ibuf, GL_DYNAMIC_DRAW);
                    lru->idx_off = d->idx_off; lru->idx_dma = d->idx_dma; lru->first = d->first;
                    lru->count = d->count; lru->prim_mode = d->prim_mode; lru->raw_hash = rih;
                    lru->gl_count = gl_count; lru->gl_prim = gl_prim; lru->idx_type = idx_type;
                    lru->min_i = min_i; lru->max_i = max_i; lru->sparse = (uint8_t)sparse;
                    lru->last_used = ++g_frame_seq;
                    ibo_id = lru->buf; ibo_off = 0;
                } else {
                    ibo_id = g_stream_ibo;
                    ibo_off = stream_upload(GL_ELEMENT_ARRAY_BUFFER, g_stream_ibo, STREAM_IBO_SZ,
                                            &g_stream_ipos, ibuf, ibytes);
                    if (ibo_off == ~0u) return;
                }
            }
            g_c_imiss++;
        }
    } else {
        min_i = d->first;
        max_i = d->first + d->count - 1;
        uint32_t span = d->count;
        sparse = (span > 8192u);
        if (d->prim_mode == 8) {
            int use_u32 = (d->count > 65535u);
            idx_type = use_u32 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
            uint32_t ibytes = gl_count * (use_u32 ? 4u : 2u);
            uint8_t *ibuf = ensure_buf(&g_idx_scratch, &g_idx_cap, ibytes);
            if (!ibuf) return;
            if (use_u32) {
                uint32_t *o = (uint32_t *)ibuf;
                for (uint32_t q = 0; q + 3 < d->count; q += 4, o += 6) {
                    o[0] = q; o[1] = q + 1; o[2] = q + 2; o[3] = q; o[4] = q + 2; o[5] = q + 3;
                }
            } else {
                uint16_t *o = (uint16_t *)ibuf;
                for (uint32_t q = 0; q + 3 < d->count; q += 4, o += 6) {
                    o[0] = (uint16_t)q; o[1] = (uint16_t)(q + 1); o[2] = (uint16_t)(q + 2);
                    o[3] = (uint16_t)q; o[4] = (uint16_t)(q + 2); o[5] = (uint16_t)(q + 3);
                }
            }
            ibo_id = g_stream_ibo;
            ibo_off = stream_upload(GL_ELEMENT_ARRAY_BUFFER, g_stream_ibo, STREAM_IBO_SZ,
                                    &g_stream_ipos, ibuf, ibytes);
            if (ibo_off == ~0u) return;
        }
    }

    // Resolve / cache vertex buffer
    GLuint vbo_id = 0;
    uint32_t vbo_off = 0;
    uint32_t n_verts = sparse ? d->count : (max_i - min_i + 1u);
    const uint8_t *attr_bases[16] = {0};
    for (uint32_t j = 0; j < nattrs && !sparse; j++)
        attr_bases[j] = resolve_attr_span(d, d->voff[attrs[j].attr], min_i, max_i, attrs[j].stride);

    uint64_t t3 = now_ns(); g_ns_ibo += t3 - t2;
    if (sparse) g_c_sparse++;

    uint64_t data_hash = 0;
    int try_vbo_cache = (use_cache && !sparse && attr_bases[0] != 0);
    uint32_t vbkt = (uint32_t)(((d->voff[0] >> 4) ^ (min_i * 2654435761u) ^ (n_verts << 8) ^ (uint32_t)vfmt_hash) & (CACHE_BUCKETS - 1u));
    VboEntry *vb0 = &g_vbos[vbkt * 4u];
    VboEntry *vc = 0;
    if (try_vbo_cache) {
        data_hash = sample_hash_mem(attr_bases[0], (n_verts - 1u) * attrs[0].stride + 16u);
        for (uint32_t j = 1; j < nattrs; j++) {
            if (attr_bases[j] && (attrs[j].stride != attrs[0].stride ||
                (uint32_t)(d->voff[attrs[j].attr] - d->voff[0]) >= attrs[0].stride)) {
                data_hash ^= sample_hash_mem(attr_bases[j], (n_verts - 1u) * attrs[j].stride + 16u) * 0x9e3779b97f4a7c15ULL;
            }
        }
        for (int i = 0; i < 4; i++) {
            VboEntry *e = &vb0[i];
            if (e->buf && e->voff0 == d->voff[0] && e->min_i == min_i && e->span == n_verts &&
                e->attr_mask == active_mask && e->vfmt_hash == vfmt_hash && e->data_hash == data_hash) {
                e->last_used = ++g_frame_seq;
                vc = e; break;
            }
        }
    }

    int norm_dc = 0;
    float pminx = 1e9f, pmaxx = -1e9f, pminy = 1e9f, pmaxy = -1e9f;
    if (vc) {
        vbo_id = vc->buf; vbo_off = 0;
        pminx = vc->pminx; pmaxx = vc->pmaxx; pminy = vc->pminy; pmaxy = vc->pmaxy;
        g_vbo_hits++;
    } else {
        g_c_vmiss++;
        uint32_t vbytes = n_verts * stride_bytes;
        uint8_t *vbuf = ensure_buf(&g_vert_scratch, &g_vert_cap, vbytes);
        if (!vbuf) return;
        if (!sparse) {
            for (uint32_t i = 0; i < n_verts; i++) {
                uint8_t *vd = vbuf + i * stride_bytes;
                uint32_t gidx = min_i + i;
                for (uint32_t j = 0; j < nattrs; j++) {
                    const uint8_t *sp = attr_bases[j]
                        ? (attr_bases[j] + i * attrs[j].stride)
                        : d->vptr_slow(attrs[j].attr, gidx);
                    if (sp) convert_attr_elem(vd + attrs[j].dst_off, sp, &attrs[j]);
                    else __builtin_memset(vd + attrs[j].dst_off, 0, 4);
                }
                if (!d->is3d && attrs[0].tf == 2) {
                    float px, py;
                    __builtin_memcpy(&px, vd + attrs[0].dst_off, 4);
                    __builtin_memcpy(&py, vd + attrs[0].dst_off + 4, 4);
                    if (px < pminx) pminx = px; if (px > pmaxx) pmaxx = px;
                    if (py < pminy) pminy = py; if (py > pmaxy) pmaxy = py;
                }
            }
        } else {
            for (uint32_t i = 0; i < d->count; i++) {
                uint8_t *vd = vbuf + i * stride_bytes;
                uint32_t gidx = d->indexed ? ridx[i] : (d->first + i);
                for (uint32_t j = 0; j < nattrs; j++) {
                    const uint8_t *sp = d->vptr_slow(attrs[j].attr, gidx);
                    if (sp) convert_attr_elem(vd + attrs[j].dst_off, sp, &attrs[j]);
                    else __builtin_memset(vd + attrs[j].dst_off, 0, 4);
                }
                if (!d->is3d && attrs[0].tf == 2) {
                    float px, py;
                    __builtin_memcpy(&px, vd + attrs[0].dst_off, 4);
                    __builtin_memcpy(&py, vd + attrs[0].dst_off + 4, 4);
                    if (px < pminx) pminx = px; if (px > pmaxx) pmaxx = px;
                    if (py < pminy) pminy = py; if (py > pmaxy) pmaxy = py;
                }
            }
        }
        if (try_vbo_cache) {
            VboEntry *lru = &vb0[0];
            for (int i = 0; i < 4; i++) {
                if (!vb0[i].buf) { lru = &vb0[i]; break; }
                if (vb0[i].last_used < lru->last_used) lru = &vb0[i];
            }
            if (!lru->buf) glGenBuffers(1, &lru->buf);
            bind_vao_cached(g_vao);
            glBindBuffer(GL_ARRAY_BUFFER, lru->buf);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vbytes, vbuf, GL_DYNAMIC_DRAW);
            lru->voff0 = d->voff[0]; lru->min_i = min_i; lru->span = n_verts;
            lru->attr_mask = active_mask; lru->vfmt_hash = vfmt_hash; lru->data_hash = data_hash;
            lru->vao_mask = 0; lru->vao_vfmt = 0;
            lru->pminx = pminx; lru->pmaxx = pmaxx; lru->pminy = pminy; lru->pmaxy = pmaxy;
            lru->last_used = ++g_frame_seq;
            vc = lru;
            vbo_id = lru->buf; vbo_off = 0;
        } else {
            vbo_id = g_stream_vbo;
            vbo_off = stream_upload(GL_ARRAY_BUFFER, g_stream_vbo, STREAM_VBO_SZ,
                                    &g_stream_vpos, vbuf, vbytes);
            if (vbo_off == ~0u) return;
        }
    }

    if (!d->is3d) {
        if (!(pminx >= -2048.f && pmaxx <= 4096.f && pminy >= -2048.f && pmaxy <= 4096.f)) return;
        if (d->tex_off == 0xdc8000u && (d->surf_off == d->display0 || d->surf_off == d->display1) &&
            pminx >= -1.01f && pmaxx <= 1.01f && pminy >= -1.01f && pmaxy <= 1.01f)
            norm_dc = 1;
    }

    uint64_t t4 = now_ns(); g_ns_vbo += t4 - t3;

    // Bind texture & shader
    int tex_is_fbo = 0;
    uint32_t pre_th = g_tex_hits;
    GLuint tex_id = bind_texture_cached(d, &tex_is_fbo);
    if (d->tex_ptr && !tex_is_fbo && g_tex_hits == pre_th && tex_id) g_c_tmiss++;
    uint64_t t5 = now_ns(); g_ns_tex += t5 - t4;
    GLuint prog = use_vp ? vp->prog : (d->is3d ? g_prog_fixed3d : g_prog_2d);
    use_prog_cached(prog);

    GLint u_tex = use_vp ? vp->u_tex : (d->is3d ? g_f3d_tex : g_2d_tex);
    GLint u_ht  = use_vp ? vp->u_hastex : (d->is3d ? g_f3d_hastex : g_2d_hastex);
    GLint u_aop = use_vp ? vp->u_aop : (d->is3d ? g_f3d_aop : g_2d_aop);
    GLint u_ar  = use_vp ? vp->u_aref : (d->is3d ? g_f3d_aref : g_2d_aref);
    GLint u_ma  = use_vp ? vp->u_modalpha : (d->is3d ? g_f3d_modalpha : g_2d_modalpha);
    ProgUniformCache *uc = use_vp ? &vp->uc : (d->is3d ? &g_f3d_uc : &g_2d_uc);

    if (tex_id) bind_tex0_cached(tex_id);
    if (!uc->valid) glUniform1i(u_tex, 0);
    int ht = tex_id ? 1 : 0;
    if (!uc->valid || uc->hastex != ht) { glUniform1i(u_ht, ht); uc->hastex = ht; }

    int alpha_op = 0;
    if (d->alpha_en) {
        uint32_t fn = d->alpha_func & 7u;
        alpha_op = (fn == 7u) ? 0 : (int)(fn + 1u);
    } else if (!d->blend_en && tex_id && !tex_is_fbo) {
        alpha_op = 8;
    }
    float aref = (float)d->alpha_ref;
    int ma = (d->blend_en || d->alpha_en) ? 1 : 0;
    if (!uc->valid || uc->aop != alpha_op) { glUniform1i(u_aop, alpha_op); uc->aop = alpha_op; }
    if (!uc->valid || uc->aref != aref)    { glUniform1f(u_ar, aref);      uc->aref = aref; }
    if (!uc->valid || uc->modalpha != ma)  { glUniform1i(u_ma, ma);        uc->modalpha = ma; }

    if (!d->is3d) {
        if (norm_dc) glUniform4f(g_2d_xform, 1.0f, 0.0f, -1.0f, 0.0f);
        else glUniform4f(g_2d_xform, 2.0f / (float)surf_w, -1.0f, 2.0f / (float)surf_h, -1.0f);
    }
    if (!use_vp) {
        float ts = ((d->vfmt[8] & 15u) == 5u) ? (1.0f / 4096.0f) : 1.0f;
        if (!uc->valid || uc->ts != ts) {
            glUniform2f(d->is3d ? g_f3d_tscale : g_2d_tscale, ts, ts);
            uc->ts = ts;
        }
    }
    uc->valid = 1;

    // Bind vertex array & attributes
    GLuint target_ibo = (need_ibo && ibo_id) ? ibo_id : 0;
    if (vc) {
        sync_default_attrs(active_mask);
        if (vc->vao && vc->vao_vfmt == vfmt_hash && vc->vao_mask == active_mask && vc->vao_ibo == target_ibo) {
            bind_vao_cached(vc->vao);
        } else {
            if (!vc->vao) glGenVertexArrays(1, &vc->vao);
            bind_vao_cached(vc->vao);
            uint32_t off_bits = vc->vao_mask & ~active_mask;
            while (off_bits) {
                uint32_t k = (uint32_t)__builtin_ctz(off_bits);
                off_bits &= off_bits - 1u;
                glDisableVertexAttribArray(k);
            }
            glBindBuffer(GL_ARRAY_BUFFER, vbo_id);
            for (uint32_t j = 0; j < nattrs; j++) {
                glEnableVertexAttribArray(attrs[j].attr);
                glVertexAttribPointer(attrs[j].attr, attrs[j].sz, attrs[j].gl_type, attrs[j].gl_norm,
                                      (GLsizei)stride_bytes, (void *)(uintptr_t)attrs[j].dst_off);
            }
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, target_ibo);
            vc->vao_vfmt = vfmt_hash; vc->vao_mask = active_mask; vc->vao_ibo = target_ibo;
        }
        uint64_t t5_done;
        if (target_ibo) glDrawElements(gl_prim, (GLsizei)gl_count, idx_type, (void *)0);
        else glDrawArrays(gl_prim, 0, (GLsizei)gl_count);
        (void)t5_done;
    } else {
        bind_vao_cached(g_vao);
        sync_attr_mask(active_mask);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_id);
        for (uint32_t j = 0; j < nattrs; j++) {
            glVertexAttribPointer(attrs[j].attr, attrs[j].sz, attrs[j].gl_type, attrs[j].gl_norm,
                                  (GLsizei)stride_bytes, (void *)(uintptr_t)(vbo_off + attrs[j].dst_off));
        }
        if (target_ibo) {
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, target_ibo);
            glDrawElements(gl_prim, (GLsizei)gl_count, idx_type, (void *)(uintptr_t)ibo_off);
        } else {
            glDrawArrays(gl_prim, 0, (GLsizei)gl_count);
        }
    }
    uint64_t t6 = now_ns(); g_ns_gl += t6 - t5;
    if (d->is3d) {
        static uint32_t log3_keys[64], log3_cnt;
        uint32_t key = d->vp_start ^ (d->vfmt[0] << 2) ^ (d->vfmt[1] << 10) ^ (d->vfmt[7] << 18) ^ (d->surf_off << 3);
        uint32_t j = 0; while (j < log3_cnt && log3_keys[j] != key) j++;
        if (j == log3_cnt && log3_cnt < 64) {
            log3_keys[log3_cnt++] = key;
            const uint32_t *vq = d->vp_prog + d->vp_start * 4;
            if (d->surf_off == 0x14d0000u || d->tex_off == 0x14d0000u) {
                uint8_t *p0 = d->vptr_slow(0, min_i);
                float fx = 0, fy = 0, fz = 0;
                if (p0) {
                    uint32_t ux = ((uint32_t)p0[0]<<24)|((uint32_t)p0[1]<<16)|((uint32_t)p0[2]<<8)|p0[3];
                    uint32_t uy = ((uint32_t)p0[4]<<24)|((uint32_t)p0[5]<<16)|((uint32_t)p0[6]<<8)|p0[7];
                    uint32_t uz = ((uint32_t)p0[8]<<24)|((uint32_t)p0[9]<<16)|((uint32_t)p0[10]<<8)|p0[11];
                    __builtin_memcpy(&fx, &ux, 4); __builtin_memcpy(&fy, &uy, 4); __builtin_memcpy(&fz, &uz, 4);
                }
                __android_log_print(4, "CellGPU", "  Quad14d off=0x%x tex=0x%x v0=(%.3g,%.3g,%.3g) c36=(%.3g,%.3g,%.3g,%.3g) c15=(%.3g,%.3g,%.3g,%.3g)",
                                    d->surf_off, d->tex_off, fx, fy, fz,
                                    d->vp_const[36*4], d->vp_const[36*4+1], d->vp_const[36*4+2], d->vp_const[36*4+3],
                                    d->vp_const[15*4], d->vp_const[15*4+1], d->vp_const[15*4+2], d->vp_const[15*4+3]);
            }
            __android_log_print(4, "CellGPU", "Draw3D#%u off=0x%x %ux%u vp=%d(st=%u,in=%u,w=%08x/%08x) prim=%u cnt=%u idx=%d fmt=%x/%x/%x/%x/%x/%x voff=%x/%x/%x/%x am=0x%x tex=0x%x/%x(%ux%u,ptr=%d,fbo=%d) bl=%u(%x,%x) al=%u(%x,%u) dep=%u(%x,%u)",
                                log3_cnt, d->surf_off, surf_w, surf_h, use_vp, d->vp_start, use_vp ? vp->insns : 0u,
                                vq[0], vq[1], d->prim_mode, d->count, d->indexed,
                                d->vfmt[0], d->vfmt[1], d->vfmt[2], d->vfmt[3], d->vfmt[7], d->vfmt[8],
                                d->voff[0], d->voff[1], d->voff[2], d->voff[7],
                                active_mask, d->tex_off, d->tex_fmt, d->tex_wh >> 16, d->tex_wh & 0xffff,
                                tex_id != 0, tex_is_fbo, d->blend_en, d->blend_s, d->blend_d,
                                d->alpha_en, d->alpha_func, d->alpha_ref, d->depth_en, d->depth_func, d->depth_write);
            if (use_vp && (d->vfmt[7] & 0xf0)) {
                static uint32_t skin_keys[16], skin_cnt;
                uint32_t sk = d->vp_start ^ (d->vfmt[1] << 8) ^ (d->vfmt[7] << 16) ^ d->count;
                uint32_t k = 0; while (k < skin_cnt && skin_keys[k] != sk) k++;
                if (k == skin_cnt && skin_cnt < 16) {
                    skin_keys[skin_cnt++] = sk;
                    uint32_t min_b = 255, max_b = 0;
                    for (uint32_t vi = min_i; vi <= max_i; vi++) {
                        uint8_t *p7 = d->vptr_slow(7, vi);
                        if (p7) for (int c = 0; c < 4; c++) { if (p7[c] < min_b) min_b = p7[c]; if (p7[c] > max_b) max_b = p7[c]; }
                    }
                    uint8_t *p1 = d->vptr_slow(1, min_i), *p7 = d->vptr_slow(7, min_i);
                    __android_log_print(4, "CellGPU", "  SkinCheck#%u st=%u span=%u-%u fmt1=%x fmt7=%x bone=%u..%u p1=%02x%02x%02x%02x p7=%02x%02x%02x%02x",
                                        skin_cnt, d->vp_start, min_i, max_i, d->vfmt[1], d->vfmt[7], min_b, max_b,
                                        p1?p1[0]:0,p1?p1[1]:0,p1?p1[2]:0,p1?p1[3]:0,
                                        p7?p7[0]:0,p7?p7[1]:0,p7?p7[2]:0,p7?p7[3]:0);
                }
            }
        }
    } else {
        static uint32_t log2_keys[16], log2_cnt;
        uint32_t key = d->surf_off ^ d->tex_fmt ^ d->vfmt[0] ^ (d->blend_en << 16) ^ (d->alpha_en << 17);
        uint32_t j = 0; while (j < log2_cnt && log2_keys[j] != key) j++;
        if (j == log2_cnt && log2_cnt < 16) {
            log2_keys[log2_cnt++] = key;
            __android_log_print(4, "CellGPU", "Draw2D#%u off=0x%x %ux%u prim=%u cnt=%u idx=%d fmt=%x/%x/%x tex=0x%x/%x(%ux%u,ptr=%d) bl=%u al=%u",
                                log2_cnt, d->surf_off, surf_w, surf_h, d->prim_mode, d->count, d->indexed,
                                d->vfmt[0], d->vfmt[3], d->vfmt[8], d->tex_off, d->tex_fmt,
                                d->tex_wh >> 16, d->tex_wh & 0xffff, tex_id != 0, d->blend_en, d->alpha_en);
        }
    }

    if (!fbo->gpu_owned) {
        uint32_t p = d->surf_pitch ? d->surf_pitch : surf_w * 4;
        if (d->vram && d->surf_off <= d->vram_size && (uint64_t)surf_h * p <= d->vram_size - d->surf_off)
            fbo->cpu_hash = vram_img_hash(d->vram + d->surf_off, surf_w, surf_h, p);
        fbo->gpu_owned = 1;
    }
    g_draws++;
}

void gpu_gles_stats(uint32_t *draws, uint32_t *vbo_hits, uint32_t *tex_hits, uint32_t *shaders) {
    if (draws) *draws = g_draws;
    if (vbo_hits) *vbo_hits = g_vbo_hits;
    if (tex_hits) *tex_hits = g_tex_hits;
    if (shaders) *shaders = g_shaders;
    if (g_c_3d > 100) {
        __android_log_print(4, "CellGPU", "Prof d2=%u d3=%u im=%u vm=%u tm=%u sp=%u ms(fbo=%llu vp=%llu ibo=%llu vbo=%llu tex=%llu gl=%llu)",
                            g_c_2d, g_c_3d, g_c_imiss, g_c_vmiss, g_c_tmiss, g_c_sparse,
                            (unsigned long long)(g_ns_fbo / 1000000ULL),
                            (unsigned long long)(g_ns_vp / 1000000ULL),
                            (unsigned long long)(g_ns_ibo / 1000000ULL),
                            (unsigned long long)(g_ns_vbo / 1000000ULL),
                            (unsigned long long)(g_ns_tex / 1000000ULL),
                            (unsigned long long)(g_ns_gl / 1000000ULL));
    }
    g_ns_fbo = g_ns_vp = g_ns_ibo = g_ns_vbo = g_ns_tex = g_ns_gl = 0;
    g_c_imiss = g_c_vmiss = g_c_tmiss = g_c_sparse = g_c_2d = g_c_3d = 0;
    g_draws = g_vbo_hits = g_tex_hits = 0;
}
