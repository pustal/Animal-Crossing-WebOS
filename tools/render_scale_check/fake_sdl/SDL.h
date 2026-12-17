/**
 * @file SDL.h
 * @brief The two SDL declarations webos_render_scale.c uses, for the desktop
 *        check (harness.c implements them on an EGL pbuffer).
 */
#ifndef RENDER_SCALE_CHECK_FAKE_SDL_H
#define RENDER_SCALE_CHECK_FAKE_SDL_H

typedef struct SDL_Window SDL_Window;

/** Size of the pbuffer standing in for the TV's window. */
void SDL_GL_GetDrawableSize(SDL_Window *window, int *width, int *height);

#endif
