#!/bin/sh
# Builds out/xinput9_1_0.dll (64-bit). Needs Python 3 with "pip install ziglang" (Zig compiles for Windows from any OS)
# and the libraries get-deps.sh downloads into deps/ (or point IMGUI, MINHOOK and SDL elsewhere).
# DEV=1 ./build.sh makes the developer build (adds the memory image used to study the game's encrypted code).
set -e
cd "$(dirname "$0")"; HERE=$(pwd)
IMGUI=${IMGUI:-$HERE/deps/imgui}; MINHOOK=${MINHOOK:-$HERE/deps/minhook}; SDL=${SDL:-$HERE/deps/SDL3-3.4.22}; SDLLIB=${SDLLIB:-$HERE/deps/sdl3build/libSDL3.a}
[ -f "$IMGUI/imgui.cpp" ] && [ -f "$MINHOOK/src/hook.c" ] && [ -f "$SDLLIB" ] || { echo "Run ./get-deps.sh first"; exit 1; }
ZIG="python3 -m ziglang"; T="-target x86_64-windows-gnu"
OBJ=$HERE/obj; mkdir -p "$OBJ" out
DEFS=""; [ "${DEV:-0}" != "0" ] && DEFS="-DSOR_DEV"
for f in buffer hook trampoline; do $ZIG cc $T -O2 -c "$MINHOOK/src/$f.c" -I"$MINHOOK/include" -o "$OBJ/mh_$f.o"; done
$ZIG cc $T -O2 -c "$MINHOOK/src/hde/hde64.c" -o "$OBJ/mh_hde64.o"
for f in imgui imgui_draw imgui_tables imgui_widgets; do [ -f "$OBJ/$f.o" ] || $ZIG c++ $T -O2 -std=c++17 -fno-exceptions -fno-rtti -DIMGUI_DISABLE_DEMO_WINDOWS -c "$IMGUI/$f.cpp" -I"$IMGUI" -o "$OBJ/$f.o"; done
[ -f "$OBJ/imgui_impl_dx11.o" ] || $ZIG c++ $T -O2 -std=c++17 -fno-exceptions -fno-rtti -c "$IMGUI/backends/imgui_impl_dx11.cpp" -I"$IMGUI" -o "$OBJ/imgui_impl_dx11.o"
cd src
$ZIG c++ $T -shared -O2 -s -std=c++17 -fno-exceptions -fno-rtti $DEFS \
  -I"$IMGUI" -I"$IMGUI/backends" -I"$MINHOOK/include" -I"$SDL/include" -DSDL_MAIN_HANDLED -DIMGUI_DISABLE_DEMO_WINDOWS \
  main.cpp perf.cpp hooks.cpp gamecode.cpp d3d.cpp overlay.cpp display.cpp input.cpp pad.cpp net.cpp movies.cpp dump.cpp dev.cpp fixes.cpp online.cpp saves.cpp inflate.cpp menu.cpp prompts.cpp world.cpp coop.cpp worldlist.cpp mpfix.cpp link.cpp p2p.cpp split.cpp players.cpp collect.cpp coopfix.cpp worldsync.cpp devscene.cpp chaos.cpp io.cpp story.cpp gyro.cpp options.cpp update.cpp mp.cpp gfx.cpp mapmarks.cpp unload.cpp guest.cpp mm.cpp ff.cpp tp.cpp radar.cpp stutter.cpp uiq.cpp \
  "$OBJ"/mh_*.o "$OBJ"/imgui*.o xinput9_1_0.def \
  "$SDLLIB" -ld3d11 -ldxgi -lwindowscodecs -lole32 -loleaut32 -luuid -lws2_32 -lwinmm -lshell32 -luser32 -lgdi32 \
  -lwinhttp -lsetupapi -limm32 -lversion -lcfgmgr32 -ladvapi32 -o "${OUT:-../out/xinput9_1_0.dll}"
echo "built ${OUT:-out/xinput9_1_0.dll}"
# The P2P helper: a small 32-bit program that runs Iron Brigade Reborn's ibr_net.dll (32-bit) for the mod. Ship it with
# that DLL in SunsetOverdriveReborn\p2p\ (ibr_net.dll: https://github.com/KowabungaOfficial/Iron-Brigade-Reborn).
cd "$HERE" && $ZIG cc -target x86-windows-gnu -O2 -s p2p/sor_p2p.c -o out/sor_p2p.exe -lws2_32 && echo "built out/sor_p2p.exe"
