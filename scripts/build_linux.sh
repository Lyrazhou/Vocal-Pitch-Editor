#!/usr/bin/env bash
# Builds VocalPitchEditor on Linux (native).
# Requirements: cmake, ninja, g++, JUCE deps (see README.md), libmp3lame-dev for MP3 export
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release "$@"
cmake --build build-linux --target VocalPitchEditor -j"$(nproc)"
echo "Output: build-linux/VocalPitchEditor_artefacts/Release/VocalPitchEditor"
