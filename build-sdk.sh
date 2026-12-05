#!/usr/bin/env bash
# Build JE-8086 2 (the native front end src/JE8086Plugin.cpp around the engine) into build/sdk/"sd88me - VST - JE-8086"/ (arm64 only: the
# emulator's JIT has no 32-bit ARM backend). The engine archive comes from ./build.sh engine aarch64 (Docker, gcc); the front end is
# compiled in the same image against the plugin framework headers. The 1.x wrapper build is still ./build.sh.
#   ./build-sdk.sh            build and validate the ARM64 folder with MPC Plugin SDK 1.1
#   ./build-sdk.sh test       tests/run.sh (ASan/UBSan, your ROM) + the builder's host_sim on a native build
#   ./build-sdk.sh beta       same build with the separate "JE-8086 2 Beta" identity (JE8B) and optional local ROM
#   ./build-sdk.sh stage <so> validate and stage an externally cross-compiled ARM64 Release binary
# MPC_SDK: optional SDK 1.1 checkout. MPC_VST: mpc-vst-plugins (wrapper/engine.h). JE_ROMS: your ROM folder (default ~/roms/JP800015).
# JE_SKIN_PROFILE: use a different skin profile for an explicit hardware test.
set -euo pipefail
cd "$(dirname "$0")"
source tools/sdk-path.sh
source tools/engine-libs.sh
MV="${MPC_VST:-$PWD/build/deps/mpc-vst-plugins}"
MODE="${1:-release}"
IMAGE=xenia-a64-builder
NAME="JE-8086"; UID_="'J','E','8','6'"; UIDS=JE86; SLUG=je8086
case "$MODE" in
  release|test|stage) ;;
  beta) NAME="JE-8086 2 Beta"; UID_="'J','E','8','B'"; UIDS=JE8B; SLUG=je80862beta ;;
  *) sed -n '5,8p' "$0" >&2; exit 1 ;;
esac
FOLDER="build/sdk/sd88me - VST - $NAME"
python3 tools/gen_sdk_params.py

if [ "$MODE" = test ]; then
  MPC_SDK="$SDK" MPC_VST="$MV" tests/run.sh
  # A plain native build, a scratch plugin folder with your ROM and the matching SDK simulator.
  mkdir -p build/sdk-native
  engine_library_paths build/x86
  g++ -std=c++17 -O2 -g -fPIC -shared -fvisibility=hidden -I"$SDK/framework" -I"$MV/wrapper" -Isrc -o build/sdk-native/je8086.so src/JE8086Plugin.cpp \
    -Wl,--start-group "${engine_paths[@]}" -Wl,--end-group -lpthread -ldl -lm
  scratch="$(mktemp -d)"; trap 'rm -rf "$scratch"' EXIT
  mkdir -p "$scratch/VST/je8086"; cp -r "${JE_ROMS:-$HOME/roms/JP800015}" "$scratch/VST/je8086/roms"; cp plugin.json "$scratch/"
  HS=build/sdk-native/host_sim
  g++ -std=c++17 -O2 -I"$SDK/framework" -I"$SDK/tools/host-sim" -o "$HS" "$SDK/tools/host-sim/host_sim.cpp" -ldl -lpthread -lm
  # dump: the JSON only (the emulator logs to stdout as it boots)
  MPC_PLUGIN_FOLDER="$scratch" "$HS" build/sdk-native/je8086.so dump 2>/dev/null | python3 -c '
import json, sys
t = sys.stdin.read(); d = json.JSONDecoder()
for i, c in enumerate(t):
    if c in "{[":
        try: obj, _ = d.raw_decode(t[i:]); break
        except ValueError: pass
else: sys.exit("host_sim dump: no JSON in its output")
json.dump(obj, sys.stdout, indent=1)' > build/sdk-native/params.json
  MPC_PLUGIN_FOLDER="$scratch" "$HS" build/sdk-native/je8086.so test --notes 60,64,67 --wav build/sdk-native/test.wav 2>&1 \
    | grep -v 'MIPS:\|LCD:\|^ \|GMT 2000\|HOTX\|_log@\|operator()\|Latency\|Resampler\|thread priority'
  exit "${PIPESTATUS[0]}"
fi

if [ "$MODE" = stage ]; then
  BINARY="${2:?usage: ./build-sdk.sh stage <arm64-binary>}"
else
  MV="$(cd "$MV" && pwd)"
  MPC_VST="$MV" ./build.sh engine aarch64
  BINARY="build/sdk/$SLUG-arm64.so"
  mkdir -p build/sdk
  docker image inspect "$IMAGE" >/dev/null 2>&1 || docker build -q -t "$IMAGE" -f scripts/Dockerfile scripts
  docker run --rm -u "$(id -u):$(id -g)" -v "$PWD":/b -v "$SDK":/sdk:ro -v "$MV":/mv:ro -w /b "$IMAGE" aarch64-linux-gnu-g++ \
    -std=c++17 -O2 -fPIC -shared -fvisibility=hidden -fvisibility-inlines-hidden -fno-gnu-unique -ffunction-sections -fdata-sections \
    -Wall -Wextra -mcpu=cortex-a76 -I/sdk/framework -I/mv/wrapper -Isrc \
    -DJE_NAME="\"$NAME\"" -DJE_UID="$UID_" \
    -o "$BINARY" src/JE8086Plugin.cpp vst/build/engine/libje8086_all.a \
    -Wl,--gc-sections,--strip-debug,-z,defs -Wl,--version-script=/sdk/tools/exports.map -Wl,--exclude-libs,ALL -static-libstdc++ -static-libgcc -ldl -lpthread -lm
fi

mkdir -p build/sdk
scratch="$(mktemp -d build/sdk/stage.XXXXXXXX)"; trap 'rm -rf "$scratch"' EXIT
stage="$scratch/${FOLDER##*/}"
mkdir -p "$stage/VST/je8086/roms"
cp "$BINARY" "$stage/VST/$SLUG-arm64.so"
python3 - "$NAME" "$SLUG" "$UIDS" "$stage" <<'PY'
import json, sys
from pathlib import Path
name, slug, uid, folder = sys.argv[1:]
folder = Path(folder)
m = json.loads(Path("plugin.json").read_text(encoding="utf-8"))
m.update(name=name, uid=uid, file64="VST/%s-arm64.so" % slug)
(folder / "plugin.json").write_text(json.dumps(m, indent=2) + "\n", encoding="utf-8")
version = ".".join((m["version"].split(".") + ["0"] * 4)[:4])
(folder / "version.xml").write_text('<?xml version="1.0" encoding="utf-8"?>\n<plugincontent version="1.0">\n'
                                    '    <version>%s</version>\n    <uiversion>0.1.0.0</uiversion>\n</plugincontent>\n' % version,
                                    encoding="utf-8")
PY
cp -r release/je8086/. "$stage/VST/je8086/"; cp LICENSE CREDITS.md "$stage/"
cp "$SDK/LICENSE" "$stage/MPC-Plugin-SDK-LICENSE.txt"
# a beta for the device gets your ROM inside its folder (mpc_remote.py update replaces the whole folder); never a release
ROMS="${JE_ROMS:-$HOME/roms/JP800015}"
if [ "$MODE" = beta ] && [ -d "$ROMS" ]; then
  find "$ROMS/" -maxdepth 1 -type f ! -name '*Zone.Identifier' -exec cp -t "$stage/VST/je8086/roms/" {} +
fi
# The cropped profile showed a blank editor on MPC One Gen 2 firmware 3.10.1.12.
python3 tools/make_tui.py --profile "${JE_SKIN_PROFILE:-reference}"
cp -r skins "$stage/Plugin Skins"
python3 tools/validate_sdk.py "$SDK" "$stage"
rm -rf "$FOLDER"
mv "$stage" "$FOLDER"
echo "built: $FOLDER"
