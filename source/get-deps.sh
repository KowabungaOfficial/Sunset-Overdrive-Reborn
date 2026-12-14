#!/bin/sh
# Downloads what the build uses into deps/: Dear ImGui 1.91.5 (MIT), MinHook (BSD 2-clause), SDL 2.32.10 for MinGW
# (zlib), and DXVK 3.2.1 (zlib), whose 64-bit d3d11.dll and dxgi.dll ship in the release's dxvk folder.
set -e
cd "$(dirname "$0")"; mkdir -p deps; cd deps
if [ ! -f imgui/imgui.cpp ]; then
  git clone -q https://github.com/ocornut/imgui.git imgui
  git -C imgui checkout -q f401021d5a5d56fe2304056c391e78f81c8d4b8f
fi
if [ ! -f minhook/src/hook.c ]; then
  git clone -q https://github.com/TsudaKageyu/minhook.git minhook
  git -C minhook checkout -q 6c159f4e551edaff1bc00b4dd267fa53bfabca74
fi
if [ ! -f SDL2-2.32.10/x86_64-w64-mingw32/lib/libSDL2.a ]; then
  curl -sSL -o sdl.tar.gz https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.tar.gz
  echo "83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2  sdl.tar.gz" | sha256sum -c -
  tar xzf sdl.tar.gz && rm sdl.tar.gz
fi
if [ ! -f dxvk-3.2.1/x64/d3d11.dll ]; then
  curl -sSL -o dxvk.tar.gz https://github.com/doitsujin/dxvk/releases/download/v3.2.1/dxvk-3.2.1.tar.gz
  echo "18798917339c189a6b310f7f72a52fb85bbffc3b2c947b7934b5d271e522405c  dxvk.tar.gz" | sha256sum -c -
  tar xzf dxvk.tar.gz && rm dxvk.tar.gz
fi
echo "deps ready"
