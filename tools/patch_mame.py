#!/usr/bin/env python3
# license:BSD-3-Clause
"""Apply the PS5 OSD changes to an upstream MAME tree.

Usage: patch_mame.py <mame source dir>

The PS5 port lives in its own OSD directory (src/osd/ps5, copied by
build.sh).  Only four upstream files need changes, all guarded so the
other OSDs build exactly as before:

  * scripts/src/3rdparty.lua - bx/bimg/bgfx are not built for OSD=ps5
  * scripts/src/main.lua     - and not linked
  * src/osd/modules/lib/osdobj_common.cpp - the PS5 modules are registered
                               first, so "auto" selects them
  * src/lib/util/unicode.cpp - wide strings converted as UTF-16 on the PS5
                               (16-bit wchar_t, which libc++'s codecvt
                               facets do not handle there)

Every edit is idempotent: running the script twice changes nothing.
"""

import pathlib
import sys

MARK = "PS5 OSD"


def patch(path, edits):
    text = path.read_text(encoding="utf-8")
    if MARK in text:
        print(f"  {path}: already patched")
        return
    for edit in edits:
        old, new = edit[0], edit[1]
        expected = edit[2] if len(edit) > 2 else 1
        if text.count(old) != expected:
            sys.exit(f"error: {path}: expected {expected} match(es) for:\n{old}")
        text = text.replace(old, new)
    path.write_text(text, encoding="utf-8")
    print(f"  {path}: patched")


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    root = pathlib.Path(sys.argv[1])

    bx_header = (
        "--------------------------------------------------\n"
        "-- BX library objects\n"
    )
    portaudio_header = (
        "--------------------------------------------------\n"
        "-- PortAudio library objects\n"
    )
    patch(root / "scripts/src/3rdparty.lua", [
        (bx_header,
         f"-- {MARK}: no bgfx for the PS5\n"
         "if _OPTIONS[\"osd\"]~=\"ps5\" then\n\n" + bx_header),
        (portaudio_header,
         f"end -- {MARK}\n\n" + portaudio_header),
    ])

    patch(root / "scripts/src/main.lua", [
        ("\tlinks {\n"
         "\t\t\"bgfx\",\n"
         "\t\t\"bimg\",\n"
         "\t\t\"bx\",\n"
         "\t\t\"ocore_\" .. _OPTIONS[\"osd\"],\n"
         "\t}\n",
         f"\t-- {MARK}: no bgfx for the PS5\n"
         "\tif _OPTIONS[\"osd\"]~=\"ps5\" then\n"
         "\t\tlinks {\n"
         "\t\t\t\"bgfx\",\n"
         "\t\t\t\"bimg\",\n"
         "\t\t\t\"bx\",\n"
         "\t\t}\n"
         "\tend\n"
         "\tlinks {\n"
         "\t\t\"ocore_\" .. _OPTIONS[\"osd\"],\n"
         "\t}\n"),
    ])

    # wchar_t is 16 bits wide on the PS5, but libc++ only knows that for
    # Windows and AIX (_LIBCPP_SHORT_WCHAR), so its codecvt facets read four
    # bytes per wchar_t and throw range_error.  Wide strings are converted
    # as UTF-16 by hand there.
    patch(root / "src/lib/util/unicode.cpp", [
        ("std::wstring wstring_from_utf8(std::string_view utf8string)\n"
         "{\n"
         "#ifdef _WIN32\n",
         "std::wstring wstring_from_utf8(std::string_view utf8string)\n"
         "{\n"
         f"#if defined(__PROSPERO__) // {MARK}: 16-bit wchar_t, UTF-16\n"
         "\tstd::wstring result;\n"
         "\tresult.reserve(utf8string.length());\n"
         "\twhile (!utf8string.empty())\n"
         "\t{\n"
         "\t\tchar32_t ch;\n"
         "\t\tint const count = uchar_from_utf8(&ch, utf8string);\n"
         "\t\tif (count <= 0)\n"
         "\t\t{\n"
         "\t\t\tch = 0xfffd;\n"
         "\t\t\tutf8string.remove_prefix(1);\n"
         "\t\t}\n"
         "\t\telse\n"
         "\t\t{\n"
         "\t\t\tutf8string.remove_prefix(count);\n"
         "\t\t}\n"
         "\t\tif (ch >= 0x10000)\n"
         "\t\t{\n"
         "\t\t\tch -= 0x10000;\n"
         "\t\t\tresult.push_back(wchar_t(0xd800 | (ch >> 10)));\n"
         "\t\t\tresult.push_back(wchar_t(0xdc00 | (ch & 0x3ff)));\n"
         "\t\t}\n"
         "\t\telse\n"
         "\t\t{\n"
         "\t\t\tresult.push_back(wchar_t(ch));\n"
         "\t\t}\n"
         "\t}\n"
         "\treturn result;\n"
         "#elif defined(_WIN32)\n"),
        ("std::string utf8_from_wstring(std::wstring_view string)\n"
         "{\n"
         "#ifdef _WIN32\n",
         "std::string utf8_from_wstring(std::wstring_view string)\n"
         "{\n"
         f"#if defined(__PROSPERO__) // {MARK}: 16-bit wchar_t, UTF-16\n"
         "\tstd::string result;\n"
         "\tresult.reserve(string.length());\n"
         "\tfor (std::size_t i = 0; i < string.length(); i++)\n"
         "\t{\n"
         "\t\tchar32_t ch = char16_t(string[i]);\n"
         "\t\tif ((ch >= 0xd800) && (ch < 0xdc00) && ((i + 1) < string.length())\n"
         "\t\t\t\t&& (char16_t(string[i + 1]) >= 0xdc00) && (char16_t(string[i + 1]) < 0xe000))\n"
         "\t\t{\n"
         "\t\t\tch = 0x10000 + ((ch - 0xd800) << 10) + (char16_t(string[++i]) - 0xdc00);\n"
         "\t\t}\n"
         "\t\telse if ((ch >= 0xd800) && (ch < 0xe000))\n"
         "\t\t{\n"
         "\t\t\tch = 0xfffd;\n"
         "\t\t}\n"
         "\t\tresult.append(utf8_from_uchar(ch));\n"
         "\t}\n"
         "\treturn result;\n"
         "#elif defined(_WIN32)\n"),
    ])

    patch(root / "src/osd/modules/lib/osdobj_common.cpp", [
        ("void osd_common_t::register_options()\n{\n",
         "void osd_common_t::register_options()\n{\n"
         f"#if defined(OSD_PS5) // {MARK}: registered first so \"auto\" picks them\n"
         "\tREGISTER_MODULE(m_mod_man, MONITOR_PS5);\n"
         "\tREGISTER_MODULE(m_mod_man, SOUND_PS5);\n"
         "\tREGISTER_MODULE(m_mod_man, JOYSTICKINPUT_PS5);\n"
         "#endif\n\n"),
    ])


if __name__ == "__main__":
    main()
