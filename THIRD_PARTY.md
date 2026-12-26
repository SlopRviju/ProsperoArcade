# Third-party software and credits

ProsperoArcade is an **unofficial** port of MAME. It is not made, endorsed or supported by the MAME team, Sony, or any of
the projects below. Please don't report its problems to them.

## Licence of the whole

| Part | Licence |
| --- | --- |
| The PS5 layer (`src/osd/ps5`), build rules and tools, unless a file says otherwise | BSD-3-Clause |
| Title runtime (`tools/title/title_runtime.c`, `title.ld`, `title.map`) | GPL-3.0-or-later |
| MAME as a whole | GPL-2.0-or-later (most files BSD-3-Clause, some LGPL-2.1-or-later, CC0) |
| **The compiled program (`eboot.bin`)** | **GPL-3.0-or-later**: MAME's "or later" joins it with the SDK's GPL-3.0-or-later |

The text of GPL-3.0 is in [LICENSE](LICENSE), that of BSD-3-Clause in `LICENSE-BSD-3-Clause.txt`. Every build has the
licences of its parts in its `licenses/` folder.

**Source code of a released build**: <https://github.com/SlopRviju/ProsperoArcade> at the tag of that release. Its `tools/build.sh`
downloads everything else at the versions below, applies the changes and builds the same program.

## What it is built from

| Project | Used for | Version | Licence |
| --- | --- | --- | --- |
| [MAME](https://github.com/mamedev/mame), © 1997-2026 MAMEdev and contributors | the emulator | tag `mame0289`, commit `f34f02505e32c1993c6a782b6814232cbfc74e36` | GPL-2.0-or-later |
| [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) by John Törnblom and contributors | compiler set-up, C and C++ libraries, system library stubs | v0.45 | GPL-3.0-or-later |
| [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) by Mihawk-99, with ps5-native-app-boilerplate code by BlackBearReloaded | converter from ELF to a PS5 module, signer, generator of `libc.prx`; no Sony file is used | commit `f410e67a0241b3e8edcdbcd2a9b285dfc4a412ed` | GPL-3.0-or-later |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) | HTTPS for the artwork | 3.6.8 | Apache-2.0 or GPL-2.0-or-later |
| libc++, libc++abi, libunwind ([LLVM](https://llvm.org)), from the SDK | C++ library | SDK v0.45 | Apache-2.0 with LLVM exception |

From MAME's `3rdparty` folder: asio (BSL-1.0), asmjit (zlib), expat (MIT), FLAC (BSD-3-Clause), glm (MIT),
libjpeg (IJG: *this software is based in part on the work of the Independent JPEG Group*), linenoise (BSD-2-Clause),
Lua, lua-linenoise, lua-zlib, lsqlite3 and LuaFileSystem (MIT), LZMA SDK (public domain), minimp3 (CC0), nanosvg (zlib),
pugixml (MIT), RapidJSON (MIT), SoftFloat 3 (BSD-3-Clause), sol2 (MIT), SQLite (public domain), stb_truetype and
stb_image (MIT or public domain), utf8proc (MIT), WDL FFT (zlib), ymfm (BSD-3-Clause), zlib (zlib), zstd (BSD-3-Clause).

The game list is drawn with [Roboto](https://github.com/googlefonts/roboto) (Apache-2.0, © Google) and MAME's own pixel
font (CC0).

`src/osd/ps5/ps5raster.cpp` follows MAME's software renderer (`rendersw.hxx`, © Aaron Giles, BSD-3-Clause) and implements the
[Scale2x](https://www.scale2x.it) algorithm by Andrea Mazzoleni from its description, without its code.

## Changes made to MAME (2026)

The build script downloads the unmodified MAME above and then changes it, always in the same way:

- `tools/patch_mame.py`: leaves out bgfx for the PS5, registers the PS5 modules, converts UTF-16 text by hand where
  `wchar_t` is 16 bits;
- `patches/vsnetscr-konamigx.patch`: graphics of *Versus Net Soccer* (`konamigx.cpp`, `konamigx_v.cpp`, `konamigx.h`,
  `k054156_k054157_k056832.cpp`, `k053936.cpp`), and the flags that declared the game and the K054539's sound imperfect;
- the new folder `src/osd/ps5` and its build rules in `scripts/src/osd`.

These changes are not part of MAME: a problem they cause is ours, not MAMEdev's.

## Services used while running

- [ArcadeDB](https://adb.arcadeitalia.net) by Motoschifo: pictures and descriptions of the selected game, downloaded one
  at a time and kept on the console. They belong to their authors. Set `ps5_artwork 0` in `mame.ini` to turn this off.

## Thanks

To MAMEdev and the hundreds of people who documented these machines; to the PS5 homebrew scene, above all John Törnblom
(SDK, ELF loader), Mihawk-99 and BlackBearReloaded (native title tooling), LightningMods and the etaHEN contributors, and
aydencharles of [OnionHEN](https://github.com/aydencharles/onionHEN) (the jailbreak-on-demand protocol this title uses).

## Trademarks

MAME® is a registered trademark of Gregory Ember. It is used here only to say what this program is a port of; the project
does not use MAME's logo. PlayStation, PS5 and DualSense are trademarks of Sony Interactive Entertainment. Names of
games, companies and machines belong to their owners.
