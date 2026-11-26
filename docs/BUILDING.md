# Building

## Requirements

* CMake 3.24+
* macOS: Xcode 15+ (universal arm64 + x86_64 by default, macOS 11+ deployment target)
* Windows: Visual Studio 2022 or newer (x64)
* Linux (development/CI only): GCC 12+ or Clang 15+, plus ALSA/X11/freetype development packages for the GUI

## Configure and build

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Options:

| Option | Default | |
|---|---|---|
| `NPB_BUILD_APP` | ON | JUCE desktop app |
| `NPB_BUILD_CLI` | ON | `npb` command-line tool |
| `NPB_BUILD_TESTS` | ON | test suite |
| `NPB_NAM_CORE_DIR`, `NPB_EIGEN_DIR`, `NPB_JUCE_DIR` | empty | use local checkouts instead of fetching |
| `NPB_ENABLE_ASIO` + `NPB_ASIO_SDK_DIR` | OFF | Windows ASIO (needs Steinberg's SDK; WASAPI works without it) |

Pinned dependency revisions are in `cmake/Dependencies.cmake`. Bump them deliberately and run the full test suite and
`npb qc` on every bundled model.

## Continuous integration (`.github/workflows`)

* `ci.yml` — every push/PR: core tests on Linux, macOS and Windows; `npb qc` on bundled models; C++ vs Python
  cross-validation; desktop app compile + headless launch with page screenshots (uploaded as artifacts).
* `macos.yml` — tags `v*` or manual: universal build, tests, DMG via `installer/macos/make_dmg.sh`.
* `windows.yml` — tags `v*` or manual: x64 build, tests, Inno Setup installer via `installer/windows/installer.iss`.

## Signing and notarisation

Release workflows sign only when secrets exist; otherwise artifacts are suffixed `-unsigned`.

macOS (repository secrets):

| Secret | |
|---|---|
| `MACOS_CERT_P12_BASE64` | Developer ID Application certificate exported as .p12, base64-encoded |
| `MACOS_CERT_PASSWORD` | .p12 password |
| `MACOS_SIGN_IDENTITY` | e.g. `Developer ID Application: Name (TEAMID)` |
| `APPLE_ID`, `APPLE_TEAM_ID`, `APPLE_APP_PASSWORD` | notarytool credentials (app-specific password) |

The app is built with the hardened runtime and the `audio-input` entitlement; the DMG is signed, notarised and stapled.

Windows: `WINDOWS_CERT_PFX_BASE64`, `WINDOWS_CERT_PASSWORD` (Authenticode, SHA-256, timestamped).

## Releasing

```
git tag v0.1.0
git push origin v0.1.0
```

Both release workflows build, test, package and attach the DMG and installer to the GitHub release.
