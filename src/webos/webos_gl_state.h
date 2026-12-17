/**
 * @file webos_gl_state.h
 * @brief Saves and restores the GL state the webOS layer's own drawing touches.
 *
 * The port's renderer tracks GL state itself and skips calls it thinks are
 * redundant, so anything drawn behind its back (the info overlay, the
 * internal-resolution scaling) must leave every piece of state exactly as it
 * found it.
 */
#ifndef ACWEBOS_GL_STATE_H
#define ACWEBOS_GL_STATE_H

#include <GLES3/gl3.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The state saved by webos_gl_state_save(). */
typedef struct WebosGlState {
    GLint program, vao, array_buffer, active_texture, texture0, sampler0;
    GLint draw_framebuffer, read_framebuffer;
    GLint viewport[4], scissor_box[4];
    GLint blend_src_rgb, blend_dst_rgb, blend_src_alpha, blend_dst_alpha, blend_eq_rgb, blend_eq_alpha;
    GLboolean blend, depth_test, cull_face, scissor_test, stencil_test, depth_mask;
    GLboolean color_mask[4];
    GLint unpack_alignment;
    GLfloat clear_color[4];
} WebosGlState;

/** Records the current state into @p state. */
void webos_gl_state_save(WebosGlState *state);

/** Puts back everything webos_gl_state_save() recorded. */
void webos_gl_state_restore(const WebosGlState *state);

#ifdef __cplusplus
}
#endif

#endif /* ACWEBOS_GL_STATE_H */
