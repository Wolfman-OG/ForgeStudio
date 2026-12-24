# ForgeStudio

Local AI coding workspace built on `llama.cpp`, written in C++20 with Qt 6.

Current state: Stage 2 (hardware scan). The window shows the detected hardware.
`forgestudio --scan` prints it and saves `~/.local/share/forgestudio/hardware_baseline.json`.

## Requirements
Ubuntu 24.04 or a distribution based on it, x86_64.

## Build
    sudo apt install cmake g++ qt6-base-dev libvulkan-dev dpkg-dev file
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure
    (cd build && cpack -G DEB)

## Install and run
    sudo apt install ./build/forgestudio_*.deb
    forgestudio --workspace ~/projects/example
