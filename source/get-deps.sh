#!/bin/sh
# Downloads what the build uses into deps/: Dear ImGui 1.91.5 (MIT), MinHook (BSD 2-clause), SDL 3.4.22 (zlib, built
# here as a static library for Windows with Zig, CMake and Ninja: only its controller, vibration and sensor parts),
# GamepadMotionHelpers (MIT, gyro calibration and player space) and DXVK 3.2.1 (zlib), whose 64-bit d3d11.dll and
# dxgi.dll ship in the release's dxvk folder.
# Needs: git, curl, tar, cmake, ninja, and Python 3 with "pip install ziglang".
set -e
cd "$(dirname "$0")"; HERE=$(pwd); mkdir -p deps; cd deps
if [ ! -f imgui/imgui.cpp ]; then
  git clone -q https://github.com/ocornut/imgui.git imgui
  git -C imgui checkout -q f401021d5a5d56fe2304056c391e78f81c8d4b8f
fi
if [ ! -f minhook/src/hook.c ]; then
  git clone -q https://github.com/TsudaKageyu/minhook.git minhook
  git -C minhook checkout -q 6c159f4e551edaff1bc00b4dd267fa53bfabca74
fi
if [ ! -f gmh/GamepadMotion.hpp ]; then
  git clone -q https://github.com/JibbSmart/GamepadMotionHelpers.git gmh
  git -C gmh checkout -q f1a76007ec058122a4bb6f19c816c6c0c7b7f12a
fi
if [ ! -f SDL3-3.4.22/include/SDL3/SDL.h ]; then
  curl -sSL -o sdl3src.tar.gz https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
  echo "60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427  sdl3src.tar.gz" | sha256sum -c -
  tar xzf sdl3src.tar.gz && rm sdl3src.tar.gz
fi
if [ ! -f sdl3build/libSDL3.a ]; then
  # (configuring takes a few minutes: every compiler check goes through Zig)
  cmake -S SDL3-3.4.22 -B sdl3build -G Ninja -DCMAKE_TOOLCHAIN_FILE="$HERE/tools/windows-zig.cmake" -DCMAKE_BUILD_TYPE=Release \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF -DSDL_INSTALL=OFF \
    -DSDL_AUDIO=OFF -DSDL_VIDEO=OFF -DSDL_RENDER=OFF -DSDL_GPU=OFF -DSDL_CAMERA=OFF -DSDL_DIALOG=OFF -DSDL_TRAY=OFF -DSDL_POWER=OFF \
    -DSDL_JOYSTICK=ON -DSDL_HAPTIC=ON -DSDL_HIDAPI=ON -DSDL_SENSOR=ON
  cmake --build sdl3build
fi
if [ ! -f dxvk-3.2.1/x64/d3d11.dll ]; then
  curl -sSL -o dxvk.tar.gz https://github.com/doitsujin/dxvk/releases/download/v3.2.1/dxvk-3.2.1.tar.gz
  echo "18798917339c189a6b310f7f72a52fb85bbffc3b2c947b7934b5d271e522405c  dxvk.tar.gz" | sha256sum -c -
  tar xzf dxvk.tar.gz && rm dxvk.tar.gz
fi
echo "deps ready"
