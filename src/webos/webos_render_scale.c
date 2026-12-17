/**
 * @file webos_render_scale.c
 * @brief Implementation of the internal resolution (see webos_render_scale.h).
 */
#include "webos_render_scale.h"

#include "webos_gl_state.h"
#include "webos_transfer.h"

#include <GLES3/gl3.h>
#include <SDL.h>
#include <stdio.h>

/** The port's own refresh of its window size (pc_main.c); it calls ac_SDL_GL_GetDrawableSize(). */
extern void pc_platform_update_window_size(void);

/** The offscreen framebuffer the game draws into while an internal resolution is active. */
typedef struct {
    GLuint framebuffer;
    GLuint color;          /**< RGBA8 renderbuffer. */
    GLuint depth_stencil;  /**< Depth (and stencil if the window has it) renderbuffer. */
    int width, height;     /**< Its size. */
    int drawable_width;    /**< The window size it was made for. */
    int drawable_height;
} Target;

static Target s_target;
static int s_active = 0;
/** Settings generation last applied; 0 = never (the first swap always applies). */
static unsigned s_applied_generation = 0;
/** Internal height last asked for (0 = native). */
static int s_requested_height = 0;
/** Set when the window cannot be scaled onto (logged once, then native is kept). */
static int s_unsupported = 0;

void webos_render_scale_size_for(int drawable_width, int drawable_height, int height, int *out_width,
                                 int *out_height)
{
    int width = drawable_height > 0 ? (int)((long long)height * drawable_width / drawable_height) : height;
    width += width & 1; /* even, so a 2x scale maps pixel pairs cleanly */
    *out_width  = width > 0 ? width : 2;
    *out_height = height > 0 ? height : 2;
}

void ac_SDL_GL_GetDrawableSize(SDL_Window *window, int *width, int *height)
{
    if (s_active) {
        if (width)
            *width = s_target.width;
        if (height)
            *height = s_target.height;
        return;
    }
    SDL_GL_GetDrawableSize(window, width, height);
}

static void destroy_target(void)
{
    if (s_target.framebuffer)
        glDeleteFramebuffers(1, &s_target.framebuffer);
    if (s_target.color)
        glDeleteRenderbuffers(1, &s_target.color);
    if (s_target.depth_stencil)
        glDeleteRenderbuffers(1, &s_target.depth_stencil);
    s_target = (Target){ 0 };
    s_active = 0;
}

/**
 * Depth format matching the window's own buffers (framebuffer 0 must be
 * bound), so the game behaves the same. GL_DEPTH_BITS/GL_STENCIL_BITS rather
 * than attachment queries: asking about an attachment the window does not
 * have is an error.
 */
static GLenum window_depth_format(void)
{
    GLint depth_bits = 0, stencil_bits = 0;
    glGetIntegerv(GL_DEPTH_BITS, &depth_bits);
    glGetIntegerv(GL_STENCIL_BITS, &stencil_bits);
    if (stencil_bits > 0)
        return GL_DEPTH24_STENCIL8;
    return depth_bits > 0 && depth_bits <= 16 ? GL_DEPTH_COMPONENT16 : GL_DEPTH_COMPONENT24;
}

/**
 * Makes the offscreen framebuffer for @p height lines. Expects the window
 * (framebuffer 0) to be bound. @return Whether it is complete and usable.
 */
static int create_target(int drawable_width, int drawable_height, int height)
{
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    if (samples > 0) {
        /* A blit cannot scale onto a multisampled window. The port does not ask for one on the TV. */
        if (!s_unsupported)
            fprintf(stderr, "[AC/webOS] internal resolution unavailable: the window is multisampled\n");
        s_unsupported = 1;
        return 0;
    }

    int width = 0;
    webos_render_scale_size_for(drawable_width, drawable_height, height, &width, &height);
    GLint max_size = 0;
    glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &max_size);
    if (width > max_size || height > max_size) {
        fprintf(stderr, "[AC/webOS] internal resolution %dx%d is larger than the GPU allows (%d)\n", width, height,
                (int)max_size);
        return 0;
    }

    const GLenum depth_format = window_depth_format();
    s_target.width            = width;
    s_target.height           = height;
    s_target.drawable_width   = drawable_width;
    s_target.drawable_height  = drawable_height;

    glGenRenderbuffers(1, &s_target.color);
    glBindRenderbuffer(GL_RENDERBUFFER, s_target.color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
    glGenRenderbuffers(1, &s_target.depth_stencil);
    glBindRenderbuffer(GL_RENDERBUFFER, s_target.depth_stencil);
    glRenderbufferStorage(GL_RENDERBUFFER, depth_format, width, height);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    glGenFramebuffers(1, &s_target.framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, s_target.framebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, s_target.color);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,
                              depth_format == GL_DEPTH24_STENCIL8 ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT,
                              GL_RENDERBUFFER, s_target.depth_stencil);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "[AC/webOS] internal resolution %dx%d: framebuffer incomplete (0x%04x)\n", width, height,
                (unsigned)status);
        destroy_target();
        return 0;
    }

    /* Start from black rather than whatever the memory held. */
    glBindFramebuffer(GL_FRAMEBUFFER, s_target.framebuffer);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return 1;
}

/** (Re)builds or removes the offscreen framebuffer for the current setting and window size. */
static void apply(int drawable_width, int drawable_height)
{
    WebosGlState saved;
    webos_gl_state_save(&saved);

    const int was_active = s_active;
    destroy_target();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    const int wanted = s_requested_height;
    if (wanted > 0 && wanted != drawable_height && !s_unsupported && create_target(drawable_width, drawable_height, wanted))
        s_active = 1;

    if (s_active)
        printf("[AC/webOS] internal resolution %dx%d, scaled to %dx%d\n", s_target.width, s_target.height,
               drawable_width, drawable_height);
    else if (was_active || wanted > 0)
        printf("[AC/webOS] internal resolution: native %dx%d\n", drawable_width, drawable_height);

    /* The game keeps drawing into the bound framebuffer: the offscreen one, or the window
     * (never the old offscreen one, which may just have been deleted). */
    const GLint target     = s_active ? (GLint)s_target.framebuffer : 0;
    saved.draw_framebuffer = target;
    saved.read_framebuffer = target;
    webos_gl_state_restore(&saved);

    /* Let the port pick up its new "window" size for viewports, scissors and frame copies. */
    pc_platform_update_window_size();
}

void webos_render_scale_present(int drawable_width, int drawable_height)
{
    if (!s_active)
        return;

    WebosGlState saved;
    webos_gl_state_save(&saved);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, s_target.framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST); /* the blit is clipped by the scissor box */
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const int same_size = s_target.width == drawable_width && s_target.height == drawable_height;
    glBlitFramebuffer(0, 0, s_target.width, s_target.height, 0, 0, drawable_width, drawable_height,
                      GL_COLOR_BUFFER_BIT, same_size ? GL_NEAREST : GL_LINEAR);

    webos_gl_state_restore(&saved);
}

void webos_render_scale_after_swap(SDL_Window *window)
{
    int drawable_width = 0, drawable_height = 0;
    SDL_GL_GetDrawableSize(window, &drawable_width, &drawable_height);
    if (drawable_width <= 0 || drawable_height <= 0)
        return;

    int changed = 0;
    const unsigned generation = webos_transfer_settings_generation();
    if (generation != s_applied_generation) {
        s_applied_generation = generation;
        WebosTvSettings settings;
        webos_transfer_settings(&settings);
        if (settings.internal_height != s_requested_height) {
            s_requested_height = settings.internal_height;
            changed            = 1;
        }
    }
    if (s_active && (drawable_width != s_target.drawable_width || drawable_height != s_target.drawable_height))
        changed = 1;

    if (changed)
        apply(drawable_width, drawable_height);
}
