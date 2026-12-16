#!/usr/bin/env bash
# Builds VocalPitchEditor.exe (64-bit Windows) from Linux using MinGW-w64.
# Requirements: apt install cmake ninja-build g++-mingw-w64-x86-64-posix
#               (JUCE 7.0.x is fetched automatically when ./JUCE is missing)
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build-win -G Ninja \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE=scripts/toolchain-mingw-x86_64.cmake
cmake --build build-win --target VocalPitchEditor -j"$(nproc)"
echo "Output: build-win/VocalPitchEditor_artefacts/Release/VocalPitchEditor.exe"
