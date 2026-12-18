# Build-time patches to the game code

The port in `external/ACGC-Android-Port` is used as it is, except for the
patches here. They fix crashes where the game reads past its data: the
GameCube returns junk from any address and carries on, while the TV stops the
app. Each one should go upstream; once upstream has the fix, the patch is
deleted.

How they are applied (`cmake/PatchPortSources.cmake`): at configure time the
file is copied into `build-webos/patched/`, the patch is applied to the copy,
and the copy is compiled instead of the original. The checkout itself is never
modified. If a patch stops applying after an upstream update, the configure
stops with an error saying which one.

Each patch's guard reports what it caught in `stderr.log`
(`src/webos/webos_game_guards.c`), so the cause can still be traced.

| Patch | File | What it fixes |
|---|---|---|
| `acgc/0001-c_keyframe-bounded-key-search.patch` | `src/c_keyframe.c` | `cKF_KeyCalc` searches an animation's keys for the current frame without a bound. On a table with no keys, a NaN frame or keys out of order it reads past the data until the app crashes (seen with the new-game train NPC, `ac_npc_p_sel`). The search now stops at the last key and holds its value, as it does for frames past the end; a table without keys gives 0. Valid tables give exactly the same results as before. |

To add one: make a unified diff with `a/` and `b/` prefixes and paths
relative to the port's root (`git diff` inside the checkout gives that), put
it in `acgc/`, and add an `ac_patch_port_source()` line next to the existing
one in `CMakeLists.txt`.
