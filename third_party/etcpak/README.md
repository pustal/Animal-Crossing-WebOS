# etcpak (ETC2 encoder core)

From [wolfpld/etcpak](https://github.com/wolfpld/etcpak) at commit
`c1339e71a19687ea02536c491ec6fc8493c58e80`, BSD 3-clause licence (`LICENSE.txt`).

Only the block encoder is kept (`ProcessRGB`, `Tables`, `Dither` and the
headers they need). `webos_etc2.cpp` calls `CompressEtc2Rgb` and
`CompressEtc2Rgba` to re-encode texture pack files the TV decodes from BC
(DXT) to ETC2.

One local change in `ProcessRGB.cpp` (`compressBlockTH`): a 32-bit mask
written as `(2 << 31) - 1`, an `int` overflow, is replaced by the plain
assignment it amounted to.
