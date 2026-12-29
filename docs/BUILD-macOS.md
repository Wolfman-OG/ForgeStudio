# Building ForgeStudio for macOS

## With GitHub
The workflow `.github/workflows/build-macos.yml` runs on every push. To get the app:

1. Open the repository's **Actions** tab, then **build-macos**, then the newest green run.
2. Under **Artifacts**, download `forgestudio-macos-apple-silicon` (M1 and later) or
   `forgestudio-macos-intel`.
3. Unzip, open the `.dmg` and drag ForgeStudio to Applications.

The app is not notarized, so macOS blocks the first start; allow it under
System Settings > Privacy & Security.

## On your own Mac
You need macOS 12 or newer, the Xcode command line tools, CMake, git and Qt 6.8.

    xcode-select --install
    brew install cmake
    python3 -m venv aqt && aqt/bin/pip install aqtinstall
    aqt/bin/aqt install-qt mac desktop 6.8.3 clang_64 -O "$HOME/Qt"
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/macos"
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure
    "$HOME/Qt/6.8.3/macos/bin/macdeployqt" build/forgestudio.app
    codesign --force --deep --sign - build/forgestudio.app
    open build/forgestudio.app
