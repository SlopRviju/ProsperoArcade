#!/usr/bin/env bash
# license:BSD-3-Clause
#
# Build ProsperoArcade (MAME for the PS5) with the ps5-payload-dev SDK:
# the title folder dist/PPSA99289/ with eboot.bin.
#
# Runs on Linux (WSL works).  Needs clang/lld 18 with llvm-config,
# make, python3, git, wget, unzip and zlib headers.
#
#   tools/build.sh                     every system (hours)
#   QUICK=1 tools/build.sh             only the drivers in drivers/default.txt
#   SOURCES=src/mame/rare/kinst.cpp tools/build.sh
#
# Patches in patches/*.patch are applied to the MAME tree before building.
#
# Environment:
#   PS5_WORK         work area outside the Windows drive  (~/ps5)
#   PS5_PAYLOAD_SDK  SDK location         ($PS5_WORK/ps5-payload-sdk, fetched if missing)
#   MAME_SRC         MAME checkout        ($PS5_WORK/mame, fetched if missing)
#   JOBS             parallel jobs        (cores, capped at one per ~1.2 GB of RAM)
#   DEBUG=1          debug build (payload only)
#   PAYLOAD=1        also write the payload ELF (dist/prosperoarcade.elf)
#   INSTALL_DIR      copy the title folder there too (e.g. /mnt/d/etaHEN/games)
#
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PS5_WORK="${PS5_WORK:-$HOME/ps5}"
PS5_PAYLOAD_SDK="${PS5_PAYLOAD_SDK:-$PS5_WORK/ps5-payload-sdk}"
MAME_SRC="${MAME_SRC:-$PS5_WORK/mame}"
# MAME translation units need up to ~1.2 GB each: size the job count by RAM
mem_jobs=$(( $(awk '/MemTotal/ { print $2 }' /proc/meminfo) / 1250000 ))
JOBS="${JOBS:-$(( mem_jobs < 1 ? 1 : (mem_jobs < $(nproc) ? mem_jobs : $(nproc)) ))}"

SDK_VERSION="v0.45"
SDK_URL="https://github.com/ps5-payload-dev/sdk/releases/download/${SDK_VERSION}/ps5-payload-sdk.zip"
MAME_TAG="mame0289"
MAME_URL="https://github.com/mamedev/mame.git"
MBEDTLS_VERSION="3.6.8"
MBEDTLS_SHA256="bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b"
MBEDTLS_URL="https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-${MBEDTLS_VERSION}/mbedtls-${MBEDTLS_VERSION}.tar.bz2"

mkdir -p "$PS5_WORK"

# --- SDK -----------------------------------------------------------------
if [[ ! -x "$PS5_PAYLOAD_SDK/bin/prospero-clang++" ]]; then
	echo "==> fetching ps5-payload-sdk $SDK_VERSION"
	tmp="$(mktemp -d)"
	wget -q -O "$tmp/sdk.zip" "$SDK_URL"
	unzip -q -o "$tmp/sdk.zip" -d "$(dirname "$PS5_PAYLOAD_SDK")"
	rm -rf "$tmp"
fi
export PS5_PAYLOAD_SDK

# --- MAME ----------------------------------------------------------------
if [[ ! -f "$MAME_SRC/makefile" ]]; then
	echo "==> fetching MAME $MAME_TAG"
	git clone --depth 1 --branch "$MAME_TAG" "$MAME_URL" "$MAME_SRC"
fi

echo "==> installing the PS5 OSD into $MAME_SRC"
rm -rf "$MAME_SRC/src/osd/ps5"
cp -r "$PROJECT_DIR/src/osd/ps5" "$MAME_SRC/src/osd/ps5"
# the frontend's fonts, from the ones in the MAME tree
python3 "$PROJECT_DIR/tools/make_font.py" "$MAME_SRC" "$MAME_SRC/src/osd/ps5"
cp "$PROJECT_DIR/scripts/src/osd/ps5.lua" "$PROJECT_DIR/scripts/src/osd/ps5_cfg.lua" "$MAME_SRC/scripts/src/osd/"
python3 "$PROJECT_DIR/tools/patch_mame.py" "$MAME_SRC"

# --- Mbed TLS (the frontend's artwork download) ----------------------------
# copied next to MAME's own libraries, again only when it or its settings change
tls_archive="$PS5_WORK/mbedtls-$MBEDTLS_VERSION.tar.bz2"
tls_dir="$MAME_SRC/3rdparty/mbedtls"
tls_stamp="$MBEDTLS_SHA256 $(sha256sum < "$PROJECT_DIR/src/osd/ps5/ps5tls.h")"
if [[ "$(cat "$tls_dir/.prosperoarcade" 2>/dev/null)" != "$tls_stamp" ]]; then
	if [[ ! -f "$tls_archive" ]]; then
		echo "==> fetching Mbed TLS $MBEDTLS_VERSION"
		wget -q -O "$tls_archive.part" "$MBEDTLS_URL"
		mv "$tls_archive.part" "$tls_archive"
	fi
	echo "$MBEDTLS_SHA256  $tls_archive" | sha256sum -c --quiet -
	tmp="$(mktemp -d)"
	python3 -I -c 'import sys, tarfile; tarfile.open(sys.argv[1]).extractall(sys.argv[2], filter="data")' "$tls_archive" "$tmp"
	rm -rf "$tls_dir"
	mkdir -p "$tls_dir"
	cp -r "$tmp/mbedtls-$MBEDTLS_VERSION/include" "$tmp/mbedtls-$MBEDTLS_VERSION/library" "$tmp/mbedtls-$MBEDTLS_VERSION/LICENSE" "$tls_dir/"
	rm -rf "$tmp"
	cat "$PROJECT_DIR/src/osd/ps5/ps5tls.h" >> "$tls_dir/include/mbedtls/mbedtls_config.h"
	echo "$tls_stamp" > "$tls_dir/.prosperoarcade"
fi

# driver fixes kept as patches (e.g. the Konami GX / VS Net Soccer fixes)
for patch in "$PROJECT_DIR"/patches/*.patch; do
	[[ -f "$patch" ]] || continue
	if git -C "$MAME_SRC" apply --reverse --check "$patch" 2>/dev/null; then
		echo "  $(basename "$patch"): already applied"
	else
		git -C "$MAME_SRC" apply "$patch"
		echo "  $(basename "$patch"): applied"
	fi
done

# --- driver selection ----------------------------------------------------
DRIVER_ARGS=()
TARGET_NAME="mame"
if [[ -n "${SOURCES:-}" ]]; then
	DRIVER_ARGS+=("SOURCES=$SOURCES")
elif [[ "${QUICK:-0}" == "1" ]]; then
	list="$(grep -v '^\s*#' "$PROJECT_DIR/drivers/default.txt" | grep -v '^\s*$' | paste -sd, -)"
	DRIVER_ARGS+=("SOURCES=$list")
fi

# --- build ---------------------------------------------------------------
SDK_BIN="$PS5_PAYLOAD_SDK/bin"
CLANG_VERSION="$("$SDK_BIN/prospero-clang" --version | head -n1 | grep -oE '[0-9]+\.[0-9]+(\.[0-9]+)?' | head -n1)"

MAKE_ARGS=(
	TARGETOS=freebsd
	OSD=ps5
	PTR64=1
	ARCHITECTURE=_x64_clang
	CLANG_VERSION="$CLANG_VERSION"
	OVERRIDE_CC="$SDK_BIN/prospero-clang"
	OVERRIDE_CXX="$SDK_BIN/prospero-clang++"
	OVERRIDE_AR="$SDK_BIN/llvm-ar"
	# The PS5 CPU is Zen 2.  For SCE targets clang only declares the SIMD
	# intrinsics of enabled features; -mvaes just declares VAES for LZMA,
	# which checks CPUID before using it (Zen 2 has none).
	ARCHOPTS="-march=znver2 -mvaes"
	NOWERROR=1
	NO_USE_MIDI=1
	NO_USE_PORTAUDIO=1
	NO_USE_PULSEAUDIO=1
	NO_USE_PIPEWIRE=1
	USE_QTDEBUG=0
	USE_TAPTUN=0
	USE_PCAP=0
	NO_OPENGL=1
	# native x64 recompilers (asmjit); the OSD falls back to the C back end
	# at run time when the console grants no JIT memory
	TOOLS=0
	REGENIE=1
	SYMBOLS=0
	SYMLEVEL=1
	PRECOMPILE=1
	"${DRIVER_ARGS[@]}"
)
if [[ "${DEBUG:-0}" == "1" ]]; then
	MAKE_ARGS+=(DEBUG=1)
fi

# make keeps the generated driver list while it is newer than mame.lst, so a
# list left by a SOURCES/QUICK build would cut every later build down to those
# drivers (the linker drops the rest): regenerate it every time
rm -f "$MAME_SRC/build/generated/mame/mame/drivlist.cpp" "$MAME_SRC/build/generated/mame/mame.flt"

echo "==> building ($JOBS jobs)"
make -C "$MAME_SRC" -j"$JOBS" "${MAKE_ARGS[@]}"

# --- output --------------------------------------------------------------
mkdir -p "$PROJECT_DIR/dist"
rm -f "$PROJECT_DIR/dist/mame.elf" "$PROJECT_DIR/dist/mame-stripped.elf" "$PROJECT_DIR/dist/prosperoarcade.elf"

# the payload ELF only on request
if [[ "${PAYLOAD:-0}" == "1" || "${DEBUG:-0}" == "1" ]]; then
	binary="$MAME_SRC/$TARGET_NAME"
	[[ "${DEBUG:-0}" == "1" ]] && binary="${binary}d"
	"$SDK_BIN/llvm-strip" -o "$PROJECT_DIR/dist/prosperoarcade.elf" "$binary"
	echo "==> $PROJECT_DIR/dist/prosperoarcade.elf"
fi

# --- title folder (eboot.bin) ----------------------------------------------
if [[ "${DEBUG:-0}" != "1" ]]; then
	PS5_WORK="$PS5_WORK" PS5_PAYLOAD_SDK="$PS5_PAYLOAD_SDK" MAME_SRC="$MAME_SRC" \
		bash "$PROJECT_DIR/tools/make_title.sh"

	# INSTALL_DIR=/mnt/d/etaHEN/games copies the title folder there; ROMs
	# already in its roms/ are kept
	if [[ -n "${INSTALL_DIR:-}" && ! -d "$INSTALL_DIR" ]]; then
		echo "==> NOT INSTALLED: $INSTALL_DIR is not available (drive not connected?)"
	elif [[ -n "${INSTALL_DIR:-}" ]]; then
		title="$(basename "$(ls -d "$PROJECT_DIR"/dist/PPSA*/ | head -n1)")"
		mkdir -p "$INSTALL_DIR/$title/roms"
		cp "$PROJECT_DIR/dist/$title/eboot.bin" "$INSTALL_DIR/$title/"
		cp -r "$PROJECT_DIR/dist/$title/sce_sys" "$PROJECT_DIR/dist/$title/sce_module" "$PROJECT_DIR/dist/$title/language" "$INSTALL_DIR/$title/"
		cp "$PROJECT_DIR/dist/$title/roms/README.txt" "$INSTALL_DIR/$title/roms/"
		echo "==> installed in $INSTALL_DIR/$title"
	fi
fi
ls -la "$PROJECT_DIR/dist"
