/**
 * @file webos_render_scale.h
 * @brief Internal resolution: the game renders into an offscreen framebuffer
 *        of the chosen size, which is scaled onto the screen at each swap.
 *
 * The port draws to "the window" and sizes everything (viewports, scissor
 * rectangles, the frame copies it reads back for effects) from the drawable
 * size it gets from SDL_GL_GetDrawableSize(). glad/gl.h routes that call
 * here, so while an internal resolution is set the port simply sees a window
 * of that size, and all its drawing lands in the offscreen framebuffer, which
 * stays bound. At the swap, webos_present.c asks for the image to be scaled
 * onto the real window (a linear-filtered blit) before the info overlay is
 * drawn at the screen's own resolution, so its text stays sharp.
 *
 * The setting (internal_resolution in webos.ini, changed from the upload
 * page) is applied between frames, so it can change while the game runs.
 * "native", or a height equal to the screen's, renders straight to the
 * window as before: nothing extra is drawn or copied.
 */
#ifndef ACWEBOS_RENDER_SCALE_H
#define ACWEBOS_RENDER_SCALE_H

#ifdef __cplusplus
extern "C" {
#endif

struct SDL_Window;

/**
 * Stand-in for SDL_GL_GetDrawableSize() in the port's code (glad/gl.h):
 * reports the internal resolution while one is active, else the window's.
 */
void ac_SDL_GL_GetDrawableSize(struct SDL_Window *window, int *width, int *height);

/**
 * Scales the finished frame onto the window when an internal resolution is
 * active; does nothing otherwise. Called just before the overlay is drawn.
 * Leaves the GL state as it found it.
 * @param drawable_width,drawable_height The window's real drawable size.
 */
void webos_render_scale_present(int drawable_width, int drawable_height);

/**
 * Called right after each buffer swap: applies a changed setting (or a
 * changed window size) and makes sure the next frame is drawn into the
 * right framebuffer.
 */
void webos_render_scale_after_swap(struct SDL_Window *window);

/**
 * Size of a framebuffer @p height lines tall with the window's shape
 * (exposed for testing). The width is rounded to an even number.
 */
void webos_render_scale_size_for(int drawable_width, int drawable_height, int height, int *out_width,
                                 int *out_height);

#ifdef __cplusplus
}
#endif

#endif /* ACWEBOS_RENDER_SCALE_H */
