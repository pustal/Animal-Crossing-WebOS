#!/usr/bin/env bash
# run.sh
#
# Checks the BC -> ETC2 texture route used when "Texture pack memory" is set
# to ETC2 (etc2_textures = 1): see harness.c for what is checked. The images
# are synthetic; no game data is needed.
#
# With WEBOS_SDK set (the webosbrew toolchain, see README.md) and qemu-arm
# installed, the encoder is also built for the TV (ARMv7 + NEON) and its
# output checked; otherwise that step is skipped.
#
# Requirements (Linux host): gcc, g++, Mesa EGL + GLES (libegl1-mesa-dev,
# libgles2-mesa-dev); optionally qemu-user. Usage: tools/etc2_check/run.sh

set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="${here}/../.."
src="${root}/src/webos"
etcpak="${root}/third_party/etcpak"
work="$(mktemp -d)"
trap 'rm -rf "${work}"' EXIT

includes=(-I"${src}" -I"${etcpak}" -I"${root}/third_party/bcdec" -I"${here}")
etcpak_sources=("${etcpak}/ProcessRGB.cpp" "${etcpak}/Tables.cpp" "${etcpak}/Dither.cpp")

arm_dir=""
gxx="${WEBOS_SDK:-}/bin/arm-webos-linux-gnueabi-g++"
if [[ -n "${WEBOS_SDK:-}" && -x "${gxx}" ]] && command -v qemu-arm > /dev/null; then
    gcc_arm="${WEBOS_SDK}/bin/arm-webos-linux-gnueabi-gcc"
    mkdir -p "${work}/arm-obj" "${work}/arm-out"
    for f in "${etcpak_sources[@]}" "${src}/webos_etc2.cpp"; do
        "${gxx}" -std=c++17 -O2 -w "${includes[@]}" -c "${f}" -o "${work}/arm-obj/$(basename "${f}").o"
    done
    "${gcc_arm}" -std=c11 -O2 "${includes[@]}" -c "${here}/encode_cli.c" -o "${work}/arm-obj/encode_cli.o"
    "${gxx}" -static -o "${work}/encode_cli" "${work}"/arm-obj/*.o -lm
    qemu-arm "${work}/encode_cli" "${work}/arm-out"
    arm_dir="${work}/arm-out"
    echo "ARM (TV) encoder output: ${arm_dir}"
else
    echo "WEBOS_SDK or qemu-arm missing: skipping the TV build of the encoder"
fi

mkdir -p "${work}/x86-obj"
for f in "${etcpak_sources[@]}" "${src}/webos_etc2.cpp"; do
    g++ -std=c++17 -O2 -w "${includes[@]}" -c "${f}" -o "${work}/x86-obj/$(basename "${f}").o"
done
gcc -std=c11 -O1 -Wall -Wextra -D_GNU_SOURCE "${includes[@]}" -o "${work}/harness" "${here}/harness.c" \
    "${src}/webos_bc_decode.c" "${src}/webos_texture_cache.c" "${work}"/x86-obj/*.o -lstdc++ -lEGL -lGLESv2 -lm

cd "${work}"
./harness ${arm_dir}
