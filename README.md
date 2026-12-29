# ForgeStudio

Local AI coding workspace built on `llama.cpp`, written in C++20 with Qt 6.

Current state: 0.17.0, a pre-release, with optional online models, build tools and Blender. It has not yet been run with a real model on real
hardware. See [HELP.md](HELP.md) to install and use it.

From a terminal: `forgestudio --workspace <dir> --ask "What is in this folder?"`. Files are
changed only with `--allow-writes`, without asking.

File tools: Read, write, patch, list and
search are confined to the workspace folder by `openat2(RESOLVE_BENEATH)`; they need
Linux 5.6 or newer.

Model server: The app runs `llama-server` on `127.0.0.1:9931` with a random
API key per run, and stops it on exit. Its log is in
`~/.local/share/forgestudio/logs/`. `--check-server` loads the model and asks one question.

Model choice: After setting up `llama.cpp` the app offers the listed models that
fit (`config/models.json`) and downloads the one you choose. `--list-models` and
`--download-model <id>` do the same without a window. Tool calling has not been verified
for these models yet; see `tests/model_tool_call.py`.

Runtime setup: On first launch the app downloads a pinned `llama.cpp`
build (`config/llama_runtime.json`), checks its SHA-256, test-runs it and falls back from
Vulkan to CPU. The Vulkan build is used only with a separate graphics card. `forgestudio --setup-runtime` does the same without a window.
The window shows the detected hardware.
`forgestudio --scan` prints it and saves `~/.local/share/forgestudio/hardware_baseline.json`.

## Requirements
x86_64. Base: Ubuntu 22.04 and Linux Mint 21. CI also installs the same `.deb` on
Ubuntu 24.04, Ubuntu 26.04 and Linux Mint 22.

Build on the base release, so the package also installs on newer ones.

## Windows and macOS (new in 0.16.0, tested only in CI)
Download the installer from the latest run of `build-windows` or `build-macos` under the
repository's Actions tab.

- Windows 10 or 11, 64-bit Intel/AMD: unzip, then run `ForgeStudio-*-windows-x64-setup.exe`. It is
  not code-signed, so SmartScreen may warn: choose More info, then Run anyway.
- macOS 12 or newer: open the `.dmg` for your processor and drag ForgeStudio to Applications. It is
  not notarized, so macOS blocks the first start; allow it under Privacy & Security.
- Neither has a sandbox: a command you approve can do anything your account can.
- On Apple Silicon `llama.cpp` uses Metal by itself, although ForgeStudio labels it "CPU".

Windows build: Visual Studio 2022, Qt 6.8, then `cmake -S . -B build -DCMAKE_PREFIX_PATH=<Qt>` and
`cmake --build build --config Release`. The installer script is `packaging/windows/forgestudio.iss`.

## Build on Linux
    sudo apt install cmake g++ qt6-base-dev libvulkan-dev libgl1-mesa-dev dpkg-dev file
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure
    (cd build && cpack -G DEB)

## Release
Create a tag `v<version>` matching `CMakeLists.txt` (the GitHub releases page can do it). CI builds,
runs the install checks and attaches the `.deb` and its SHA-256 to a pre-release.

## Install and run
    sudo apt install ./build/forgestudio_*.deb
    forgestudio --workspace ~/projects/example
