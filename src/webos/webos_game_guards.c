/**
 * @file webos_game_guards.c
 * @brief Reports from the guards the build-time patches add to the game code
 *        (patches/acgc/, see patches/README.md).
 *
 * A guard catches input the game code cannot handle, where the GameCube
 * carried on reading junk and the TV would crash. Each report goes to
 * stderr.log with what was caught, so the cause can be traced and reported
 * upstream. Only the first few are logged: a guard can fire every frame.
 */
#include <stdio.h>

/** Reports written before the rest are counted silently. */
enum { kMaxReports = 8 };

static unsigned s_keyframe_reports = 0;

/**
 * Called by cKF_KeyCalc() (patch 0001) when its key search cannot work.
 * @param reason          0: the table has no keys; 1: no key lies past the
 *                        frame although the last key does not lie before it
 *                        (the frame is NaN or the keys are out of order).
 * @param start_idx       Index of the table's first key in the animation data.
 * @param n_frames        Number of keys in the table.
 * @param frame           The frame looked up.
 * @param first_key_frame Frame of the first key (reason 1).
 * @param last_key_frame  Frame of the last key (reason 1).
 */
void webos_keyframe_guard(int reason, int start_idx, int n_frames, float frame, int first_key_frame,
                          int last_key_frame)
{
    const unsigned count = ++s_keyframe_reports;
    if (count > kMaxReports)
        return;
    if (reason == 0)
        fprintf(stderr, "[AC/webOS] keyframe guard: table without keys (start %d, keys %d, frame %f)\n", start_idx,
                n_frames, (double)frame);
    else
        fprintf(stderr,
                "[AC/webOS] keyframe guard: no key past frame %f (start %d, keys %d, first key at %d, last at %d)\n",
                (double)frame, start_idx, n_frames, first_key_frame, last_key_frame);
    if (count == kMaxReports)
        fprintf(stderr, "[AC/webOS] keyframe guard: further reports suppressed\n");
}
