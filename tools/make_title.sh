#!/usr/bin/env bash
# license:BSD-3-Clause
#
# Package the MAME build as a PS5 title folder: dist/<TITLE_ID>/ with
#
#   eboot.bin              MAME as a PS5 module (type 0xFE10), fake-signed FSELF
#   sce_module/libc.prx    the clean-room loader companion module
#   sce_sys/param.json     title identity (tools/title/sce_sys)
#   sce_sys/icon0.png      launcher icon
#   sce_sys/pic0.dds       (optional) library background image (BC7_UNORM, 3840x2160, no mipmaps)
#   sce_sys/pic1.dds       (optional) 4K library background image (BC7_UNORM, 3840x2160, no mipmaps)
#   sce_sys/snd0.at9       (optional) library background music (ATRAC9)
#   language/*/strings.mo  MAME's translations
#
# Run tools/build.sh first: this reuses its objects and libraries and only
# relinks them with the title entry point (tools/title/title_runtime.c).
#
# The ELF-to-module converter, the FSELF signer and the libc.prx emitter come
# from PS5_Vulkan (tooling/native, GPL-3.0-or-later); the repository is
# fetched into $PS5_WORK/PS5_Vulkan when PS5_VULKAN_DIR does not name one.
#
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PS5_WORK="${PS5_WORK:-$HOME/ps5}"
PS5_PAYLOAD_SDK="${PS5_PAYLOAD_SDK:-$PS5_WORK/ps5-payload-sdk}"
MAME_SRC="${MAME_SRC:-$PS5_WORK/mame}"
PS5_VULKAN_DIR="${PS5_VULKAN_DIR:-$PS5_WORK/PS5_Vulkan}"
PS5_VULKAN_URL="https://github.com/mihawk-99/PS5_Vulkan.git"
# the revision the released builds are made with
PS5_VULKAN_COMMIT="f410e67a0241b3e8edcdbcd2a9b285dfc4a412ed"
HOST_CXX="${HOST_CXX:-$(command -v clang++-18 || command -v clang++)}"

TITLE_DIR="$PROJECT_DIR/tools/title"
WORK="$PS5_WORK/title"
SDK_BIN="$PS5_PAYLOAD_SDK/bin"
SDK_LIB="$PS5_PAYLOAD_SDK/target/lib"

# loader and container constants validated by PS5_Vulkan on firmware 6.02 and 12.70;
# the module SDK must match the generated libc.prx, or the title fails to start
MODULE_SDK=0x02000009
COMPANION_SDK=0x08050001
FSELF_MAGIC=0x1D3D154F

title_id="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["titleId"])' "$TITLE_DIR/sce_sys/param.json")"
mkdir -p "$WORK"

# --- host tools ------------------------------------------------------------
if [[ ! -d "$PS5_VULKAN_DIR/tooling/native" ]]; then
	echo "==> fetching PS5_Vulkan (native title tooling)"
	git init -q "$PS5_VULKAN_DIR"
	git -C "$PS5_VULKAN_DIR" fetch -q --depth 1 "$PS5_VULKAN_URL" "$PS5_VULKAN_COMMIT"
	git -C "$PS5_VULKAN_DIR" checkout -q FETCH_HEAD
fi
native="$PS5_VULKAN_DIR/tooling/native"

tool="$WORK/ps5-native-tool"
if [[ ! -x "$tool" ]]; then
	echo "==> building ps5-native-tool"
	"$HOST_CXX" -std=c++20 -O2 \
		"$native/native_app_builder.cpp" "$native/self_container.cpp" \
		"$native/elf_object.cpp" "$native/sce_module_writer.cpp" \
		-lz -o "$tool"
fi

libc_prx="$WORK/libc.prx"
if [[ ! -f "$libc_prx" ]]; then
	echo "==> generating sce_module/libc.prx"
	"$HOST_CXX" -std=c++20 -O2 "$native/libc_builder.cpp" -o "$WORK/libc-builder"
	"$WORK/libc-builder" "$native/runtime/api-surface.txt" "$native/runtime/imports.txt" "$WORK/libc.raw.elf"
	"$tool" self --sign --in "$WORK/libc.raw.elf" --out "$libc_prx"
fi

# --- title runtime ---------------------------------------------------------
echo "==> compiling the title runtime"
"$SDK_BIN/prospero-clang" -std=c11 -O2 -Wall -ffunction-sections -fdata-sections \
	-c "$TITLE_DIR/title_runtime.c" -o "$WORK/title_runtime.o"

# emulated TLS support (-femulated-tls) from the SDK's libc
(cd "$WORK" && "$SDK_BIN/llvm-ar" x "$SDK_LIB/libc.a" emutls.o)

# --- MAME's link inputs ----------------------------------------------------
project="$MAME_SRC/build/projects/ps5/mame/gmake-freebsd-clang"
[[ -f "$project/mame.make" ]] || { echo "run tools/build.sh first" >&2; exit 2; }
cat > "$WORK/printvars.mk" <<'EOF'
printvars:
	@echo "OBJECTS=$(OBJECTS)"
	@echo "LDDEPS=$(LDDEPS)"
EOF
vars="$(make -s -C "$project" -f mame.make -f "$WORK/printvars.mk" config=release64 printvars)"
objects=$(sed -n 's/^OBJECTS=//p' <<<"$vars")
lddeps=$(sed -n 's/^LDDEPS=//p' <<<"$vars")

# --- link ------------------------------------------------------------------
wraps=()
for name in malloc free calloc realloc memalign aligned_alloc posix_memalign malloc_usable_size; do
	wraps+=("--wrap=$name")
done
# directory functions read the kernel directly (title_runtime.c)
for name in opendir fdopendir readdir closedir rewinddir dirfd; do
	wraps+=("--defsym=$name=title_$name")
done

# System module stubs a title may import from.  libScePosixForWebKit and the
# libkernel_sys/libkernel_web variants give a title null imports for what only
# they define (arc4random, mkstemp, isatty... - PS5_Vulkan's radv-link.sh
# records the crash), so those come from the SDK's libc.a instead.
stubs=()
for stub in "$SDK_LIB"/*.so; do
	case "$(basename "$stub")" in
		libScePosixForWebKit.so|libkernel_sys.so|libkernel_web.so|libc_stub_weak.so|libkernel_stub_weak.so) ;;
		*) stubs+=("$stub") ;;
	esac
done

echo "==> linking the title module"
cd "$project"
# shellcheck disable=SC2086
"$SDK_BIN/prospero-lld" -T "$TITLE_DIR/title.ld" --eh-frame-hdr \
	--exclude-libs=ALL --version-script "$TITLE_DIR/title.map" \
	--gc-sections -e _start -o "$WORK/llvm-pie.elf" \
	"${wraps[@]}" ${TITLE_LDFLAGS:-} \
	"$WORK/title_runtime.o" $objects \
	--start-group $lddeps \
		"$SDK_LIB/libc++.a" "$SDK_LIB/libc++abi.a" "$SDK_LIB/libunwind.a" \
		"$WORK/emutls.o" \
	--end-group \
	-L "$SDK_LIB" --as-needed "${stubs[@]}" \
	"$SDK_LIB/libc.a"
# libc.a comes after the system module stubs: it only supplies what no module
# exports (the *_l locale functions libc++ uses, gmtime_r, popen, __assert...)

echo "==> converting to a PS5 module"
"$tool" link --in "$WORK/llvm-pie.elf" --out "$WORK/eboot.elf" \
	--stub-dir "$SDK_LIB" --module-sdk "$MODULE_SDK" \
	--companion-sdk "$COMPANION_SDK" --file-name eboot.elf

# --- title folder ----------------------------------------------------------
app="$PROJECT_DIR/dist/$title_id"
rm -rf "$app"
mkdir -p "$app/sce_sys" "$app/sce_module"
"$tool" self --sign --in "$WORK/eboot.elf" --out "$app/eboot.bin" --magic "$FSELF_MAGIC"
cp "$libc_prx" "$app/sce_module/libc.prx"
cp "$TITLE_DIR/sce_sys/param.json" "$app/sce_sys/param.json"
for asset in icon0.png pic0.png pic1.png pic0.dds pic1.dds snd0.at9; do
	[[ -f "$TITLE_DIR/sce_sys/$asset" ]] && cp "$TITLE_DIR/sce_sys/$asset" "$app/sce_sys/$asset"
done

# MAME's translations, seen by MAME as /app0/language
for mo in "$MAME_SRC"/language/*/strings.mo; do
	[[ -f "$mo" ]] || continue
	lang="$(basename "$(dirname "$mo")")"
	mkdir -p "$app/language/$lang"
	cp "$mo" "$app/language/$lang/strings.mo"
done

# ROMs placed here are seen by MAME as /app0/roms
mkdir -p "$app/roms"
cat > "$app/roms/README.txt" <<'EOF'
ROMs can go here (.zip files, not unpacked, with MAME's names: pacman.zip ...).
MAME looks for them in this folder (/app0/roms on the console), in roms/ inside
its home folder (/mnt/usb0/mame/roms, /data/mame/roms ...), in /data/roms and in
/mnt/usb0/roms ... /mnt/usb8/roms.  None come with this program.
EOF

# the licences of all that is in the build
python3 "$PROJECT_DIR/tools/collect_licenses.py" "$MAME_SRC" "$PROJECT_DIR" "$app"

echo "==> $app"
ls -la "$app" "$app/sce_sys" "$app/sce_module"
