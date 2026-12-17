/**
 * @file harness.c
 * @brief Checks the BC -> ETC2 texture route (webos_bc_decode.c, webos_etc2.cpp,
 *        webos_texture_cache.c) on Mesa's software OpenGL ES.
 *
 * For each synthetic test image (test_images.h), stored as BC1 or BC3:
 *  1. the plain route (etc2_textures = 0) must give exactly what bcdec decodes;
 *  2. the ETC2 route must upload an ETC2 texture (RGB8 when the image is
 *     opaque, RGBA8 + EAC otherwise) that the GPU samples back close to the
 *     plain route (PSNR per channel);
 *  3. large images must land in etc2_cache/ and a second upload from the
 *     cache must give the same pixels;
 *  4. with an argument, the .etc2 files encode_cli wrote on the TV's
 *     architecture (ARMv7 + NEON, run under qemu) are checked the same way.
 *
 * Runs in the current directory (it creates etc2_cache/ there).
 * Usage: harness [dir with ARM encodes]
 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "test_images.h"
#include "webos_bc_decode.h"
#include "webos_etc2.h"
#include "webos_texture_cache.h"
#include "webos_transfer.h"

/** Minimum PSNR (dB) per channel between the ETC2 and plain routes. */
static const double kMinPsnr = 30.0;

/* ---- Stand-ins for the upload server library's settings ---- */

static int g_etc2_textures = 0;

unsigned webos_transfer_settings_generation(void) { return 1u; }

void webos_transfer_settings(WebosTvSettings *out)
{
    out->internal_height = 0;
    out->etc2_textures   = g_etc2_textures;
}

/* ---- GL helpers ---- */

static GLuint g_program, g_fbo, g_color;
static int g_fbo_w, g_fbo_h;

static const char *kVertex = "#version 300 es\n"
                             "layout(location = 0) in vec2 a_position;\n"
                             "void main() { gl_Position = vec4(a_position, 0.0, 1.0); }\n";
/* texelFetch: exact texels, no filtering, so both routes are compared pixel for pixel. */
static const char *kFragment = "#version 300 es\n"
                               "precision highp float;\n"
                               "uniform sampler2D u_tex;\n"
                               "out vec4 o_color;\n"
                               "void main() { o_color = texelFetch(u_tex, ivec2(gl_FragCoord.xy), 0); }\n";

static GLuint compile(GLenum type, const char *source)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    return shader;
}

static void setup_gl(void)
{
    g_program = glCreateProgram();
    glAttachShader(g_program, compile(GL_VERTEX_SHADER, kVertex));
    glAttachShader(g_program, compile(GL_FRAGMENT_SHADER, kFragment));
    glLinkProgram(g_program);
    glUseProgram(g_program);
    const float quad[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    GLuint vao, vbo;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
    glGenFramebuffers(1, &g_fbo);
    glGenRenderbuffers(1, &g_color);
}

/** Draws texture @p tex texel for texel into an RGBA8 target and reads it back into @p out. */
static void read_texture(GLuint tex, int width, int height, unsigned char *out)
{
    if (width != g_fbo_w || height != g_fbo_h) {
        glBindRenderbuffer(GL_RENDERBUFFER, g_color);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
        glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, g_color);
        g_fbo_w = width;
        g_fbo_h = height;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
    glViewport(0, 0, width, height);
    glBindTexture(GL_TEXTURE_2D, tex);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, out);
}

static GLuint new_texture(void)
{
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    return tex;
}

static GLint internal_format(GLuint tex)
{
    GLint format = 0;
    glBindTexture(GL_TEXTURE_2D, tex);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
    return format;
}

/** Lowest per-channel PSNR (dB) between two RGBA8 images; 99 when identical. */
static double min_psnr(const unsigned char *a, const unsigned char *b, size_t pixels, int channels)
{
    double worst = 99.0;
    for (int c = 0; c < channels; ++c) {
        double sum = 0.0;
        for (size_t i = 0; i < pixels; ++i) {
            const double d = (double)a[i * 4 + c] - (double)b[i * 4 + c];
            sum += d * d;
        }
        const double mse = sum / (double)pixels;
        const double psnr = mse == 0.0 ? 99.0 : 10.0 * log10(255.0 * 255.0 / mse);
        if (psnr < worst)
            worst = psnr;
    }
    return worst;
}

static int count_cache_files(void)
{
    char command[128];
    snprintf(command, sizeof(command), "ls %s 2>/dev/null | grep -c '\\.etc2$'", ACWEBOS_ETC2_CACHE_DIR);
    FILE *pipe = popen(command, "r");
    int count = 0;
    if (pipe && fscanf(pipe, "%d", &count) != 1)
        count = 0;
    if (pipe)
        pclose(pipe);
    return count;
}

/* ---- Checks ---- */

static int g_failures = 0;

static void check(int ok, const char *test, const char *what)
{
    printf("  %-4s %s: %s\n", ok ? "ok" : "FAIL", test, what);
    if (!ok)
        g_failures++;
}

static void run_case(const TestCase *test, const char *arm_dir)
{
    const size_t pixels = (size_t)test->width * test->height;
    unsigned char *source = malloc(pixels * 4);
    make_image(test, source);
    int bc_size = 0;
    unsigned char *bc = encode_bc(test, source, &bc_size);
    unsigned char *expected = webos_bc_decode_rgba(test->format, test->width, test->height, bc, bc_size);
    unsigned char *plain = malloc(pixels * 4), *etc2 = malloc(pixels * 4), *again = malloc(pixels * 4);
    char what[160];
    printf("%s\n", test->name);

    /* 1. Plain route. */
    g_etc2_textures = 0;
    GLuint tex = new_texture();
    ac_glCompressedTexImage2D(GL_TEXTURE_2D, 0, test->format, test->width, test->height, 0, bc_size, bc);
    read_texture(tex, test->width, test->height, plain);
    check(internal_format(tex) == GL_RGBA8 && memcmp(plain, expected, pixels * 4) == 0, test->name,
          "plain route uploads exactly the decoded RGBA8");

    /* 2. ETC2 route. */
    g_etc2_textures = 1;
    const int cache_before = count_cache_files();
    GLuint tex2 = new_texture();
    ac_glCompressedTexImage2D(GL_TEXTURE_2D, 0, test->format, test->width, test->height, 0, bc_size, bc);
    const GLint want = test->with_alpha ? WEBOS_ETC2_RGBA8 : WEBOS_ETC2_RGB8;
    snprintf(what, sizeof(what), "uploads %s (got 0x%04x)", test->with_alpha ? "RGBA8 ETC2 + EAC" : "RGB8 ETC2",
             (unsigned)internal_format(tex2));
    check(internal_format(tex2) == want, test->name, what);
    check(glGetError() == GL_NO_ERROR, test->name, "leaves no GL error");
    read_texture(tex2, test->width, test->height, etc2);
    const double psnr = min_psnr(plain, etc2, pixels, test->with_alpha ? 4 : 3);
    snprintf(what, sizeof(what), "close to the plain route: worst channel %.1f dB (min %.0f)", psnr, kMinPsnr);
    check(psnr >= kMinPsnr, test->name, what);

    /* 3. Cache. */
    const int cacheable = webos_texture_cache_worthwhile(test->width, test->height);
    const int cache_after = count_cache_files();
    snprintf(what, sizeof(what), "%s the cache (%d -> %d files)", cacheable ? "adds one entry to" : "stays out of",
             cache_before, cache_after);
    check(cache_after == cache_before + (cacheable ? 1 : 0), test->name, what);
    if (cacheable) {
        const WebosTextureKey key = webos_texture_cache_key(test->format, test->width, test->height, bc, (size_t)bc_size);
        uint32_t format = 0;
        size_t size = 0;
        unsigned char *cached = webos_texture_cache_load(&key, &format, &size);
        check(cached && (GLint)format == want, test->name, "cache entry loads back");
        free(cached);
        GLuint tex3 = new_texture();
        ac_glCompressedTexImage2D(GL_TEXTURE_2D, 0, test->format, test->width, test->height, 0, bc_size, bc);
        read_texture(tex3, test->width, test->height, again);
        check(count_cache_files() == cache_after && memcmp(again, etc2, pixels * 4) == 0, test->name,
              "second upload comes from the cache, same pixels");
        glDeleteTextures(1, &tex3);
    }

    /* 4. The TV build's encoder output. */
    if (arm_dir) {
        char path[512];
        snprintf(path, sizeof(path), "%s/%s.etc2", arm_dir, test->name);
        FILE *file = fopen(path, "rb");
        const int padded_w = (test->width + 3) / 4 * 4, padded_h = (test->height + 3) / 4 * 4;
        const size_t size = webos_etc2_size(want, padded_w, padded_h);
        unsigned char *blocks = malloc(size);
        const int read_ok = file && fread(blocks, 1, size, file) == size;
        if (file)
            fclose(file);
        check(read_ok, test->name, "ARM encode present");
        if (read_ok) {
            GLuint tex4 = new_texture();
            glCompressedTexImage2D(GL_TEXTURE_2D, 0, (GLenum)want, test->width, test->height, 0, (GLsizei)size, blocks);
            read_texture(tex4, test->width, test->height, again);
            const double arm_psnr = min_psnr(plain, again, pixels, test->with_alpha ? 4 : 3);
            const double vs_x86 = min_psnr(etc2, again, pixels, test->with_alpha ? 4 : 3);
            snprintf(what, sizeof(what), "ARM encode close to the plain route: %.1f dB (x86 encode vs ARM: %.1f dB)",
                     arm_psnr, vs_x86);
            check(arm_psnr >= kMinPsnr, test->name, what);
            glDeleteTextures(1, &tex4);
        }
        free(blocks);
    }

    glDeleteTextures(1, &tex);
    glDeleteTextures(1, &tex2);
    free(source);
    free(bc);
    free(expected);
    free(plain);
    free(etc2);
    free(again);
}

int main(int argc, char **argv)
{
    EGLDisplay dpy = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (!eglInitialize(dpy, NULL, NULL)) {
        fprintf(stderr, "eglInitialize failed\n");
        return 2;
    }
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint ctx_attr[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE };
    EGLContext ctx = eglCreateContext(dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, ctx_attr);
    if (!ctx || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
        fprintf(stderr, "context failed\n");
        return 2;
    }
    setup_gl();
    webos_bc_decode_emulate_for_testing(); /* Mesa has S3TC; take the TV's route anyway */

    for (int i = 0; i < TEST_CASE_COUNT; ++i)
        run_case(&kTestCases[i], argc > 1 ? argv[1] : NULL);

    printf(g_failures ? "%d check(s) FAILED\n" : "all checks passed\n", g_failures);
    return g_failures ? 1 : 0;
}
