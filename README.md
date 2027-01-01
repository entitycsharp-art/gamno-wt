# gamno-wt

[Русская версия (README.ru.md)](README.ru.md)

Open-source C++20/x64 internal Free Camera and Ordnance ESP overlay (DirectX 11 / DirectX 12 + ImGui) for **War Thunder**.

> **IMPORTANT — ANTI-CHEAT OFF ONLY**
>
> This tool works **ONLY with anti-cheat disabled** (for example, Test Drive, Custom Battles, replays, or launching `aces.exe` without anti-cheat). It contains no anti-cheat bypass and is distributed strictly as source code with no prebuilt binaries.

## Screenshots

| Free Cam menu | ESP menu |
| --- | --- |
| ![Free Cam menu](docs/screenshots/menu-freecam.jpg) | ![ESP menu](docs/screenshots/menu-esp.jpg) |

| Free Camera in action | Incoming SAM / Missile ESP (`[INCOMING]`) |
| --- | --- |
| ![Free Camera](docs/screenshots/freecam-active.jpg) | ![Incoming Missile ESP](docs/screenshots/missile-incoming.jpg) |

| Tank APFSDS & sabot ESP | Aircraft 20mm cannon burst ESP |
| --- | --- |
| ![Tank Shell ESP](docs/screenshots/shell-apfsds.jpg) | ![Aircraft Cannon ESP](docs/screenshots/cannon-burst.jpg) |

## Verified Target Build

- **War Thunder**: `2.63.0.54` (`aces.exe`, x64)
- Symbols and engine globals are resolved at runtime via unique `.text` byte signatures with verified `2.63.0.54` RVA fallbacks.

## Features

- **Free Camera**
  - Native debug free camera toggle (`T`) in both battle and hangar.
  - Adjustable movement speed, turbo multiplier, and FOV (`10–120 deg`).
  - Full 6-DOF controls (`WASD`, `Space` / `LCtrl`, `Q` / `E`, `LShift` turbo, `[` / `]` roll, `PgUp` / `PgDn` FOV, `R` reset).
- **Ordnance ESP**
  - **Air-to-Air missiles (AAM)** and **Air-to-Surface missiles / rockets (AGM / RKT)** with separate toggles, names, distance, speed, and velocity trails.
  - **Incoming threat detection**: highlights both seeker-locked missiles (`[LOCK]`) and enemy guided / beam-riding / SACLOS missiles heading toward your vehicle (`[INCOMING]`) in red, with off-screen directional edge arrows and a top warning banner.
  - **Shells & bullets ESP**: displays cannon shells and machine-gun rounds with caliber/type tags (`APFSDS`, `HEAT`, `HE-VT`, `APHE`, etc.), velocity trails, minimum caliber filter, range limit, and friendly toggle.
- **Cursor Unlock Fix**
  - Opening the overlay menu (`Insert`) immediately releases mouse clipping and suppresses camera spin / center-snapping without requiring `Esc` first.
- **Renderer Support**
  - Works on both **DirectX 11** and **DirectX 12** swap chains with clean two-phase hook shutdown (`End` or the `Unload` button).

## Hotkeys

| Key | Action |
| --- | --- |
| `Insert` | Toggle menu & unlock cursor |
| `T` | Toggle Free Camera |
| `W A S D` | Move camera horizontally |
| `Space` / `LCtrl` | Move camera world up / down |
| `E` / `Q` | Move camera local up / down |
| `LShift` | Turbo speed |
| `[` / `]` | Roll left / right |
| `Page Up` / `Page Down` | Zoom FOV in / out |
| `R` | Reset roll and FOV |
| `End` | Unload DLL (when game window is focused) |

## Building from Source

No prebuilt binaries are provided in this repository or in releases. Build `wt_freecam.dll` locally with Visual Studio (MSVC x64, C++20) and CMake `>= 3.20`.

Open **x64 Native Tools Command Prompt for VS** in the repository root and run:

```cmd
cmake -S . -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Or using the Visual Studio generator:

```cmd
cmake -S . -B build -A x64
cmake --build build --config Release
```

Output artifacts:

- `build/wt_freecam.dll` (or `build/Release/wt_freecam.dll`)
- `build/wt_freecam_tests.exe` — offline unit test suite (pattern scanner, RIP-relative decoding, detour lifecycle, world-to-screen math, missile classification, incoming threat math, and optional PE dump resolver verification)

### Running Offline Tests

```cmd
build\wt_freecam_tests.exe
```

Optional verification against a local `aces.exe` PE dump:

```cmd
build\wt_freecam_tests.exe path\to\aces_dump.exe
```

## Third-Party Libraries

- [Dear ImGui](third_party/imgui/LICENSE.txt) (MIT)
- [MinHook](third_party/minhook/LICENSE.txt) (BSD 2-Clause)

## License

[MIT](LICENSE)
