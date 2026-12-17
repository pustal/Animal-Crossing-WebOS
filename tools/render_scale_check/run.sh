#!/usr/bin/env bash
# run.sh
#
# Checks the internal resolution setting (webos_render_scale.c): see
# harness.c for what is checked. A pbuffer stands in for the TV's window and
# fake_sdl/SDL.h for the two SDL calls the module makes.
#
# Requirements (Linux host): gcc, Mesa EGL + GLES (libegl1-mesa-dev,
# libgles2-mesa-dev). Usage: tools/render_scale_check/run.sh

set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
src="${here}/../../src/webos"
work="$(mktemp -d)"
trap 'rm -rf "${work}"' EXIT

gcc -std=c11 -O1 -Wall -Wextra -I"${here}/fake_sdl" -I"${src}" -o "${work}/harness" "${here}/harness.c" \
    "${src}/webos_render_scale.c" "${src}/webos_gl_state.c" -lEGL -lGLESv2
"${work}/harness"
