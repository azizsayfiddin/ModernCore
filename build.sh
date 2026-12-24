#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

MSVC_DIR="${MSVC_DIR:-$HOME/opt/msvc}"
MSVC_BIN="$MSVC_DIR/bin/x86"
JOBS="${JOBS:-$(nproc)}"
export WINEDEBUG="${WINEDEBUG:--all}"

if [[ ! -x "$MSVC_BIN/cl" || ! -x "$MSVC_BIN/link" || ! -x "$MSVC_BIN/lib" ]]; then
    echo "ERROR: msvc-wine x86 tools not found in $MSVC_BIN (set MSVC_DIR if installed elsewhere)."
    exit 1
fi
if ! command -v pwsh >/dev/null; then
    echo "ERROR: pwsh not found (install powershell-bin from AUR)."
    exit 1
fi

export PATH="$MSVC_BIN:$PATH"
wineserver -p >/dev/null 2>&1 || true

OUT_DIR="build"
NET_FLAGS=(/DELAYLOAD:WINHTTP.dll winhttp.lib)
MODE_FLAGS=()
if [[ "${1:-}" == "offline" ]]; then
    OUT_DIR="build/offline"
    NET_FLAGS=()
    MODE_FLAGS=(/DMC_OFFLINE)
elif [[ -n "${1:-}" ]]; then
    echo "Usage: $0 [offline]"
    exit 1
fi

OBJ_DIR="$OUT_DIR/obj"
OUT_ASI="$OUT_DIR/ModernCore.asi"
mkdir -p "$OBJ_DIR" build
rm -f "$OBJ_DIR"/*.obj

pwsh -NoProfile -File tools/write_msvc_sources.ps1 \
    -RepoRoot . \
    -OutputPath "$OUT_DIR/compile_sources.rsp" \
    -BuildInfoPath "$OUT_DIR/build_identity.h"

PRECOMP_FLAGS=()
if [[ -f tools/gen_shaders.cpp ]]; then
    cl /nologo /O2 /MT /EHsc /std:c++20 /utf-8 \
        tools/gen_shaders.cpp \
        "/Fo:build/" "/Fe:build/gen_shaders.exe" \
        d3dcompiler.lib
    wine build/gen_shaders.exe build/precompiled_shaders.h
    PRECOMP_FLAGS=(/DMC_HAS_PRECOMPILED_SHADERS /Ibuild)
fi

EXTRA_CFLAGS=()
if [[ -n "${MC_EXTRA_CFLAGS:-}" ]]; then
    read -r -a EXTRA_CFLAGS <<< "$MC_EXTRA_CFLAGS"
fi

BUILD_ID_WIN="$(winepath -w "$PWD/$OUT_DIR/build_identity.h")"

COMMON_CFLAGS=(
    /nologo /c /O2 /GL /Gw /arch:SSE2 /MT /GR- /EHs-c- /W4 /WX
    /std:c++20 /utf-8 /DNDEBUG /DNOMINMAX
    "${EXTRA_CFLAGS[@]}"
    "${PRECOMP_FLAGS[@]}"
    "${MODE_FLAGS[@]}"
    "/FI$BUILD_ID_WIN"
    /Isrc
    "/Fo$OBJ_DIR/"
)

python3 -c '
import re, sys
raw = open(sys.argv[1], "rb").read()
text = raw.decode("utf-16" if raw.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig")
for m in re.finditer(r"(?:[^\s\"]*\"[^\"]*\"[^\s\"]*|\S+)", text):
    tok = m.group(0).strip()
    if tok.startswith("\"") and tok.endswith("\""):
        tok = tok[1:-1]
    if tok:
        sys.stdout.buffer.write(tok.replace("\\", "/").encode("utf-8") + b"\0")
' "$OUT_DIR/compile_sources.rsp" \
| xargs -0 -n 1 -P "$JOBS" cl "${COMMON_CFLAGS[@]}"

LINK_OBJS_RSP="$OUT_DIR/link_objs.rsp"
: > "$LINK_OBJS_RSP"
shopt -s nullglob
objs=("$OBJ_DIR"/*.obj)
if (( ${#objs[@]} == 0 )); then
    echo "ERROR: No .obj files found in $OBJ_DIR"
    exit 1
fi
for obj in "${objs[@]}"; do
    printf '"%s"\n' "${obj//\//\\}" >> "$LINK_OBJS_RSP"
done

link /nologo /DLL /LTCG /OPT:REF /OPT:ICF /INCREMENTAL:NO \
    "/OUT:$OUT_ASI" \
    "@$LINK_OBJS_RSP" \
    /DELAYLOAD:dxgi.dll /DELAYLOAD:d3d11.dll /DELAYLOAD:D3DCOMPILER_47.dll \
    "${NET_FLAGS[@]}" \
    delayimp.lib user32.lib gdi32.lib kernel32.lib advapi32.lib shell32.lib \
    psapi.lib winmm.lib dxgi.lib d3d11.lib dxguid.lib d3dcompiler.lib

if (( ${#MODE_FLAGS[@]} == 0 )); then
    lib /nologo "/out:$OBJ_DIR/moderncore_test.lib" "@$LINK_OBJS_RSP"
fi

cp -f "$OUT_ASI" "$OUT_DIR/ModernCore(tg @softik_inquisitor).asi"
echo "OK: $OUT_ASI"
