# Building this fork from source (Windows host)

This is the exact setup needed to build every binary this fork ships, from a clean Windows 10/11 x64 machine:

| Output | Needs |
|---|---|
| Editor (`godot.windows.editor.x86_64.exe`) | Sections 1, 2 |
| Windows export templates (debug and release, x86_64) | Sections 1, 2 |
| Android export templates (`android_debug.apk`, `android_release.apk`, `android_source.zip`, `.aar`) | Sections 1, 2, 3 |
| Web export templates (`web_debug.zip`, `web_release.zip`) | Sections 1, 2, 4 |

Linux, macOS and iOS binaries cannot be built on Windows and are out of scope.
Run every command in **PowerShell**, from the repository root. The first full build takes a long time. Plan for roughly 25 GB of free disk: `bin\` was 11 GB on the maintainer's machine after building the editor and several Windows and Android templates, and the toolchains and sources come on top.

## 1. Install the required tools

Install in this order. Versions marked "pinned" are the ones the repository's CI uses. Other versions may work, but these are the ones known to.

1. **Git**: any recent version.
2. **Python 3.10 or newer** (the build refuses older versions). Tick "Add python.exe to PATH" in the installer.
3. **SCons 4.11.1 (pinned)** and `zstandard`. `zstandard` is required on Python older than 3.14:
   ```powershell
   python -m pip install scons==4.11.1 "zstandard; python_version < '3.14'"
   scons --version
   ```
   Visual Studio 2026 needs SCons 4.10.1 or newer and Visual Studio 2022 needs 4.8.0 or newer. The build stops with an error if SCons is older.
4. **Visual Studio Build Tools** (2026 or 2022), the free "Build Tools" edition is enough. In the installer pick the workload **Desktop development with C++**, then make sure these components are ticked:
   - "MSVC ... x64/x86 build tools (Latest)"
   - "Windows 11 SDK" (or a Windows 10 SDK)
   - Only for `arch=arm64` builds: "MSVC ... ARM64/ARM64EC build tools (Latest)"

   SCons finds the compiler by itself. You do not need to open a "Developer Command Prompt".
5. **Long paths (recommended)**: clone close to the drive root, for example `C:\github\godot`, to stay clear of the 260-character path limit.

## 2. Get the sources and the Windows dependencies

```powershell
git clone <this repository's URL> godot
cd godot
git checkout polygames
```

The repository has no submodules. Download the prebuilt Windows libraries **before the first build**. They land in `%LOCALAPPDATA%\Godot\build_deps\` and the build finds them there. (If you run these commands from Git Bash instead of PowerShell, `MSYSTEM` is set and both the scripts and the build use `bin\build_deps\` instead. Use the same shell for the downloads and for `scons`.)

```powershell
python .\misc\scripts\install_d3d12_sdk_windows.py   # Direct3D 12: Mesa NIR, PIX, Agility SDK
python .\misc\scripts\install_angle.py               # ANGLE (OpenGL ES over Direct3D)
python .\misc\scripts\install_accesskit.py           # AccessKit (screen reader support)
```

Skipping the first script is the mistake most likely to break the build: Direct3D 12 is on by default and the build links against `libNIR.windows.<arch>`, a library that script downloads. If a download fails, add `d3d12=no` to the `scons` command lines below. A failed ANGLE or AccessKit download is only a warning, and the build continues without that feature.

### Build the editor and the Windows templates

Run the builds one after another. Do not start two `scons` runs at the same time. Do not run `scons --clean` unless you want to start over.

```powershell
scons platform=windows target=editor
scons platform=windows target=template_debug   arch=x86_64
scons platform=windows target=template_release arch=x86_64
```

Add `tests=yes` to the editor build if you want to run the unit tests (`bin\godot.windows.editor.x86_64.console.exe --test`). Plain `scons` (no `-j`) uses all CPU cores by default.

Results are in `bin\`. Each `.exe` has a `.console.exe` twin that keeps a console window attached. `.pdb`, `.lib` and `.exp` files are debug and link by-products and can be ignored. `bin\D3D12Core.dll` and `bin\d3d12SDKLayers.dll` must stay next to the editor and next to templates built with Direct3D 12.

Optional variants: `arch=arm64` or `arch=x86_32` (Windows templates), `disable_3d=yes extra_suffix=no3d` (3D-less build), `debug_symbols=no` (smaller `.pdb`).

## 3. Android templates (optional)

Install:

1. **JDK 17 or newer** (Temurin or OpenJDK; 21 is fine) and set `JAVA_HOME` to its folder.
2. **Android command-line tools** (https://developer.android.com/studio#command-line-tools-only). Unzip them so that `sdkmanager.bat` ends up in `C:\Android\Sdk\cmdline-tools\latest\bin\`.
3. Set the environment variable `ANDROID_HOME` to the SDK folder (for example `C:\Android\Sdk`), then open a **new** PowerShell window so it takes effect.
4. Install the SDK packages and accept the licenses:
   ```powershell
   $sm = "$env:ANDROID_HOME\cmdline-tools\latest\bin\sdkmanager.bat"
   & $sm --licenses
   & $sm "platform-tools" "platforms;android-36" "build-tools;36.1.0" "cmake;3.22.1" "ndk;29.0.14206865"
   ```
   The NDK version must be exactly `29.0.14206865`. SCons also installs it for you when it is missing.

Build every architecture for both targets with SCons, then package them with Gradle. The Gradle wrapper downloads Gradle itself, so the first run needs internet access:

```powershell
foreach ($arch in 'arm32','arm64','x86_32','x86_64') {
    scons platform=android target=template_debug   arch=$arch
    scons platform=android target=template_release arch=$arch
}
cd platform\android\java
.\gradlew.bat generateGodotTemplates
cd ..\..\..
```

Outputs in `bin\`: `android_debug.apk`, `android_release.apk`, `android_source.zip`, `godot-lib.template_debug.aar`, `godot-lib.template_release.aar`. The loop above builds all four architectures, which is the combination this guide describes. Building a subset (usually just `arm64`) shortens the build, but packaging a subset has not been tested here.

For the Android editor: `scons platform=android target=editor arch=arm64 production=yes`, then `.\gradlew.bat generateGodotEditor` in `platform\android\java`.

## 4. Web templates (optional)

1. Install **Emscripten 6.0.12 (pinned)**, which is the minimum for threads together with dynamic linking. Godot refuses anything older than 6.0.1.
   ```powershell
   git clone https://github.com/emscripten-core/emsdk.git C:\emsdk
   cd C:\emsdk
   .\emsdk.ps1 install 6.0.12
   .\emsdk.ps1 activate 6.0.12
   . .\emsdk_env.ps1        # run this in every new PowerShell window before building
   cd <repository>
   emcc --version
   ```
2. Build:
   ```powershell
   scons platform=web target=template_debug
   scons platform=web target=template_release
   ```
   Outputs: `bin\godot.web.template_debug.wasm32.zip` and `bin\godot.web.template_release.wasm32.zip`.

## 5. Install the templates into the editor

The editor looks for custom templates in `%APPDATA%\Godot\export_templates\<version>\`. The folder name is the version of your build without the commit hash. For this branch that is `4.9.dev.custom_build`. Check it with `bin\godot.windows.editor.x86_64.console.exe --version`, which prints `4.9.dev.custom_build.<hash>`. Copy and rename the files like this:

| Built file in `bin\` | Name in the template folder |
|---|---|
| `godot.windows.template_debug.x86_64.exe` | `windows_debug_x86_64.exe` |
| `godot.windows.template_debug.x86_64.console.exe` | `windows_debug_x86_64_console.exe` |
| `godot.windows.template_release.x86_64.exe` | `windows_release_x86_64.exe` |
| `godot.windows.template_release.x86_64.console.exe` | `windows_release_x86_64_console.exe` |
| `android_debug.apk`, `android_release.apk`, `android_source.zip` | same names |
| `godot.web.template_debug.wasm32.zip` | `web_debug.zip` |
| `godot.web.template_release.wasm32.zip` | `web_release.zip` |

Alternatively, point a project's export preset at the file directly ("Custom Template" in the export dialog), which needs no copying.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| `Visual Studio 2026 requires SCons 4.10.1+` | Update SCons: `python -m pip install -U scons==4.11.1`. |
| `Python 3.10 or greater required` | Install a newer Python and put it first on `PATH`. |
| Link error mentioning `libNIR.windows.x86_64` | Run `install_d3d12_sdk_windows.py` (section 2), or build with `d3d12=no`. |
| Errors about `gcc`, `ar` or MinGW on Windows | SCons did not find Visual Studio and fell back to MinGW. The C++ workload or the Windows SDK is missing. Re-run the Build Tools installer (section 1, step 4). |
| `ANDROID_HOME` missing, `sdkmanager` not found | Section 3, steps 2 and 3. Open a new PowerShell window after setting environment variables. |
| Android licenses not accepted | `& $sm --licenses` and answer `y` to every prompt. |
| `Godot requires Emscripten 6.0.1+` / `emcc` not found | Run `. C:\emsdk\emsdk_env.ps1` in the current window (section 4). |
| A build fails halfway after an interruption | Run the same command again. SCons resumes. Only if it keeps failing, delete `.sconsign5.dblite` and retry. |
