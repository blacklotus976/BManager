#!/usr/bin/env bash
# Linux build of PropertyManager (counterpart of build_imgui.bat).
# Needs: cmake, g++, libglfw3-dev, libgl-dev, nlohmann-json3-dev  (Debian/Ubuntu: apt install cmake g++ libglfw3-dev libgl-dev nlohmann-json3-dev)
# Optional, for the in-app video player: apt install libavformat-dev libavcodec-dev libswscale-dev libavutil-dev
set -euo pipefail
cd "$(dirname "$0")"
IMGUI_DIR="${IMGUI_DIR:-third_party/imgui}"
IMGUI_TAG="${IMGUI_TAG:-v1.91.9}"
if [ ! -f "$IMGUI_DIR/imgui.cpp" ]; then
    echo "--- Fetching Dear ImGui $IMGUI_TAG into $IMGUI_DIR ---"
    git clone --depth 1 -b "$IMGUI_TAG" https://github.com/ocornut/imgui "$IMGUI_DIR"
fi
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release -DIMGUI_DIR="$(realpath "$IMGUI_DIR")"
cmake --build build-linux --target PropertyManager money_test receipts_test history_test audit_test attachments_test joint_test plan_test stress_test offers_test packages_test cost_test math_test cash_test clients_test fund_test residents_test -j"$(nproc)"
ctest --test-dir build-linux --output-on-failure
echo "--- Built: build-linux/PropertyManager ---"
