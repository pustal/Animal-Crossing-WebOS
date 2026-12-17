/**
 * @file harness.c
 * @brief Checks the internal resolution (webos_render_scale.c) on Mesa's
 *        software OpenGL ES, with a 1920x1080 pbuffer as the TV's window.
 *
 * For each setting it plays the part of the port: it asks for the "window"
 * size the way pc_main.c does, draws four coloured quadrants with scissored
 * clears sized from it, reads a pixel back like the frame copies do, then
 * presents and checks that
 *  - the port sees the expected size, and draws into an offscreen
 *    framebuffer only when the setting differs from the screen's height;
 *  - the quadrants come out on the window where they belong, scaled;
 *  - presenting leaves every piece of GL state as it was;
 *  - no GL error is raised.
 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <string.h>

#include "SDL.h"
#include "webos_gl_state.h"
#include "webos_render_scale.h"
#include "webos_transfer.h"

enum { kScreenW = 1920, kScreenH = 1080 };

/* ---- Stand-ins for SDL, the port and the settings ---- */

void SDL_GL_GetDrawableSize(SDL_Window *window, int *width, int *height)
{
    (void)window;
    *width  = kScreenW;
    *height = kScreenH;
}

/** The port's idea of the window size (g_pc_window_w/h in pc_main.c). */
static int g_port_w = kScreenW, g_port_h = kScreenH;

void pc_platform_update_window_size(void)
{
    ac_SDL_GL_GetDrawableSize(NULL, &g_port_w, &g_port_h);
}

static unsigned g_generation = 1;
static int g_height = 0;

unsigned webos_transfer_settings_generation(void) { return g_generation; }

void webos_transfer_settings(WebosTvSettings *out)
{
    out->internal_height = g_height;
    out->etc2_textures   = 0;
}

/* ---- Checks ---- */

static int g_failures = 0;

static void check(int ok, const char *what)
{
    printf("  %-4s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok)
        g_failures++;
}

static const unsigned char kColors[4][4] = { { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 }, { 255, 255, 255, 255 } };

/** Clears the four quadrants of the port's window to kColors (bottom-left, bottom-right, top-left, top-right). */
static void draw_quadrants(void)
{
    glEnable(GL_SCISSOR_TEST);
    for (int q = 0; q < 4; ++q) {
        const int x = (q & 1) * g_port_w / 2, y = (q >> 1) * g_port_h / 2;
        glScissor(x, y, g_port_w / 2, g_port_h / 2);
        glClearColor(kColors[q][0] / 255.0f, kColors[q][1] / 255.0f, kColors[q][2] / 255.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
}

static int same_color(const unsigned char *a, const unsigned char *b)
{
    for (int i = 0; i < 3; ++i) {
        if (a[i] != b[i])
            return 0;
    }
    return 1;
}

/** Applies @p height as if chosen on the upload page, then plays one frame. */
static void run_setting(int height, int expect_w, int expect_h, int expect_offscreen)
{
    char what[160];
    printf("internal_resolution = %d\n", height);
    g_height = height;
    g_generation++;
    webos_render_scale_after_swap(NULL); /* the swap that ends the previous frame applies it */

    snprintf(what, sizeof(what), "port sees %dx%d (expected %dx%d)", g_port_w, g_port_h, expect_w, expect_h);
    check(g_port_w == expect_w && g_port_h == expect_h, what);
    GLint draw = -1, read = -1;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    check(expect_offscreen ? (draw != 0 && read == draw) : (draw == 0 && read == 0),
          expect_offscreen ? "game draws offscreen" : "game draws straight to the window");

    /* The game's frame, sized from what it was told. */
    glViewport(0, 0, g_port_w, g_port_h);
    draw_quadrants();
    unsigned char pixel[4] = { 0 };
    glReadPixels(g_port_w / 4, g_port_h * 3 / 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    check(same_color(pixel, kColors[2]), "frame copies (glReadPixels) read the game's frame");

    /* Distinctive state the port might have set, which presenting must keep. */
    glViewport(10, 20, 300, 400);
    glScissor(5, 6, 70, 80);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE);
    glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
    glEnable(GL_DEPTH_TEST);
    WebosGlState before, after;
    memset(&before, 0, sizeof(before));
    memset(&after, 0, sizeof(after));
    webos_gl_state_save(&before);
    webos_render_scale_present(kScreenW, kScreenH);
    webos_gl_state_save(&after);
    check(memcmp(&before, &after, sizeof(before)) == 0, "presenting leaves the GL state unchanged");

    /* What reaches the window. */
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    int placed = 1;
    for (int q = 0; q < 4; ++q) {
        const int x = (q & 1) * kScreenW / 2 + kScreenW / 4, y = (q >> 1) * kScreenH / 2 + kScreenH / 4;
        glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        placed &= same_color(pixel, kColors[q]);
    }
    glReadPixels(kScreenW - 1, kScreenH - 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    placed &= same_color(pixel, kColors[3]); /* the corner: scaled to the full window */
    check(placed, "the window shows the frame, scaled to fill it");
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)before.read_framebuffer);

    /* Reset the state changed above, as the port's next frame would. */
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    check(glGetError() == GL_NO_ERROR, "no GL error");
}

int main(void)
{
    EGLDisplay dpy = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (!eglInitialize(dpy, NULL, NULL)) {
        fprintf(stderr, "eglInitialize failed\n");
        return 2;
    }
    eglBindAPI(EGL_OPENGL_ES_API);
    /* Like the TV's window: RGBA8 with a 24-bit depth buffer, no multisampling. */
    const EGLint cfg_attr[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                                EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                                EGL_DEPTH_SIZE, 24, EGL_SAMPLES, 0, EGL_NONE };
    EGLConfig cfg;
    EGLint count = 0;
    if (!eglChooseConfig(dpy, cfg_attr, &cfg, 1, &count) || count == 0) {
        fprintf(stderr, "no pbuffer config\n");
        return 2;
    }
    const EGLint surface_attr[] = { EGL_WIDTH, kScreenW, EGL_HEIGHT, kScreenH, EGL_NONE };
    EGLSurface surface = eglCreatePbufferSurface(dpy, cfg, surface_attr);
    const EGLint ctx_attr[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE };
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
    if (surface == EGL_NO_SURFACE || !ctx || !eglMakeCurrent(dpy, surface, surface, ctx)) {
        fprintf(stderr, "pbuffer context failed\n");
        return 2;
    }

    run_setting(0, kScreenW, kScreenH, 0);    /* native: untouched */
    run_setting(720, 1280, 720, 1);           /* faster */
    run_setting(540, 960, 540, 1);            /* exactly half: the blit maps pixel pairs */
    run_setting(1440, 2560, 1440, 1);         /* rendered larger, scaled down */
    run_setting(1080, kScreenW, kScreenH, 0); /* the screen's own height: no offscreen pass */
    run_setting(900, 1600, 900, 1);
    run_setting(0, kScreenW, kScreenH, 0);    /* back to native */

    printf(g_failures ? "%d check(s) FAILED\n" : "all checks passed\n", g_failures);
    return g_failures ? 1 : 0;
}
