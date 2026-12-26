#!/usr/bin/env python3
# license:BSD-3-Clause
"""Put the licences of everything in a build next to it.

    collect_licenses.py <MAME source> <project> <title folder> [all | frontend]

Writes LICENSE.txt, THIRD_PARTY.md and licenses/ in the title's folder.  A
library without a licence file has its notice taken from its sources.
"""

import pathlib
import re
import shutil
import sys

MAME = {
    "asio": "asio/LICENSE_1_0.txt", "asmjit": "asmjit/LICENSE.md", "expat": "expat/COPYING", "glm": "glm/copying.txt",
    "libjpeg": "libjpeg/README", "linenoise": "linenoise/linenoise.c", "lsqlite3": "lsqlite3/lsqlite3.c", "lua": "lua/src/lua.h",
    "lua-linenoise": "lua-linenoise/linenoise.c", "lua-zlib": "lua-zlib/README", "luafilesystem": "luafilesystem/LICENSE",
    "minimp3": "minimp3/minimp3.h", "nanosvg": "nanosvg/LICENSE.txt", "pugixml": "pugixml/readme.txt", "softfloat3": "softfloat3/COPYING.txt",
    "sol2": "sol2/sol/sol.hpp", "sqlite3": "sqlite3/sqlite3.h", "wdlfft": "wdlfft/fft.c", "ymfm": "ymfm/LICENSE",
}
BOTH = {
    "flac": "flac/COPYING.Xiph", "lzma": "lzma/DOC/lzma-sdk.txt", "mbedtls": "mbedtls/LICENSE", "rapidjson": "rapidjson/license.txt",
    "stb": "bgfx/3rdparty/stb/LICENSE", "utf8proc": "utf8proc/LICENSE.md", "zlib": "zlib/LICENSE", "zstd": "zstd/LICENSE",
}
NOTICE = re.compile(r"copyright|permission is hereby|redistribution|public domain|cc0|disclaims", re.I)


def notice(path):
    """The comments of a source file that say who made it and what is allowed."""
    text = path.read_text(encoding="utf-8", errors="replace")
    if path.suffix not in (".c", ".h", ".hpp"):
        return text
    text = text[:12000] + "\n" + text[-4000:] if len(text) > 16000 else text
    found = [c for c in re.findall(r"/\*.*?\*/|(?:^//[^\n]*\n+)+", text, re.S | re.M) if NOTICE.search(c)]
    if not found:
        raise SystemExit(f"no notice in {path}")
    return "\n\n".join(found) + "\n"


def main():
    mame, project, title = map(pathlib.Path, sys.argv[1:4])
    # Mbed TLS's file has the whole of Apache-2.0, which is Roboto's licence too
    libraries = dict(BOTH) if sys.argv[4:] == ["frontend"] else {**MAME, **BOTH}
    out = title / "licenses"
    out.mkdir(parents=True, exist_ok=True)
    for name, file in libraries.items():
        (out / f"{name}.txt").write_text(notice(mame / "3rdparty" / file), encoding="utf-8", newline="\n")
    shutil.copy(mame / "COPYING", out / "MAME.txt")
    for file in (mame / "docs" / "legal").iterdir():
        shutil.copy(file, out / f"MAME-{file.name}.txt")
    shutil.copy(project / "LICENSE", title / "LICENSE.txt")
    shutil.copy(project / "THIRD_PARTY.md", title)
    shutil.copy(project / "LICENSE-BSD-3-Clause.txt", out)
    if (project / "CREDITS.txt").exists():
        shutil.copy(project / "CREDITS.txt", title)
    print(f"  {len(list(out.iterdir()))} licences")


main()
