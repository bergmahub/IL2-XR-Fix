# Developing IL2-XR-Fix — build, register, test

Players: use the release zip and `Install.bat` (see the main README). This page is for building from source and for
the diagnostic modes.

Layer name: `XR_APILAYER_NOVENDOR_il2_xr_fix`. It logs per-eye views and, depending on `settings.ini`, reshapes the FOV
given to the game (`fov_mode`). With `fov_mode=off` and both offsets 0 it changes no OpenXR call and only writes a log.

## What is where

| Path | What |
|---|---|
| `layer/layer.cpp` | Logging + correction code |
| `layer/fov_reshape.h` | The FOV modes (A/B/C/D), shared with `tests/fov_reshape_test.cpp` |
| `layer/framework/` | mbucchia's OpenXR-Layer-Template framework (commit in `external/TEMPLATE_COMMIT.txt`). `layer_apis.py` lists the hooked functions; `dispatch.gen.*` is generated at build time |
| `layer/settings.ini` | Default settings; copied to `bin\Release\settings.ini` on first build |
| `external/` | OpenXR-SDK, OpenXR-SDK-Source, OpenXR-MixedReality at the template's pinned commits |
| `bin\Release\` | Build output: DLL + JSON manifest + `settings.ini` |
| `scripts/` | HKCU register / unregister / on-off scripts |

## Build

Needs Visual Studio 2022 or 2026 with the C++ workload (includes CMake), Git, and Python 3.
Clone with `git clone --recurse-submodules` (or run `git submodule update --init` afterwards).
fmt 10.2.1 is downloaded by CMake on first configure. The commands below are for VS 2026; for VS 2022 use
`-G "Visual Studio 17 2022"` and the CMake under `Microsoft Visual Studio\2022\...`. A release zip is made with
`scripts\Package-Release.ps1` (see "Packaging" below).

```powershell
$cmake = "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DPython3_EXECUTABLE="$env:LOCALAPPDATA\Programs\Python\Python312\python.exe"
& $cmake --build build --config Release
```

Or open the folder in Visual Studio (File > Open > Folder), or open `build\IL2XRFix.sln` after the configure step.

Unit test (no headset):
```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe" -C Release --test-dir build
```

Close IL-2 before rebuilding (the game keeps the DLL locked while it runs).

## Register / on-off / remove (HKCU only, no admin)

For development: these register the build output in `bin\Release` directly. (The release zip's `Install.bat` instead
copies the files to `%LOCALAPPDATA%\Programs\IL2-XR-Fix` and registers that copy.) Run them from the repository folder
in a normal PowerShell; a sandboxed shell may have its own private copy of HKCU, which the game never sees.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\Register-Layer.ps1     # register bin\Release (enabled)
powershell -ExecutionPolicy Bypass -File scripts\Set-LayerEnabled.ps1   # show status
powershell -ExecutionPolicy Bypass -File scripts\Set-LayerEnabled.ps1 -Off
powershell -ExecutionPolicy Bypass -File scripts\Set-LayerEnabled.ps1 -On
powershell -ExecutionPolicy Bypass -File scripts\Unregister-Layer.ps1   # remove the registry value
```

Registry value: `HKCU\Software\Khronos\OpenXR\1\ApiLayers\Implicit`, name = full path of
`bin\Release\XR_APILAYER_NOVENDOR_il2_xr_fix.json`, DWORD `0` = on, `1` = off.
Second switch: `enabled=0` in `bin\Release\settings.ini` (layer still loads but passes everything through).
Emergency switch: environment variable `DISABLE_XR_APILAYER_NOVENDOR_il2_xr_fix=1`.

The layer only acts inside `Il-2.exe` (`only_exe` in settings.ini). Other OpenXR games still load the DLL,
but it bypasses itself right away and only writes a few lines to its own `..._<exe>.log`.

## Test in IL-2

1. Make sure SteamVR is the OpenXR runtime (it is) and that OpenXR Toolkit stays disabled, so the log shows only
   IL-2/OpenComposite + SteamVR.
2. Start SteamVR with the Steam Frame connected.
3. Launch IL-2 from Steam in VR mode as usual (OpenComposite in `bin\game` handles OpenVR→OpenXR).
4. Enter a quick mission or the free-flight cockpit. Sit still, looking straight ahead, for ~5 s.
5. Then slowly pitch your head up ~30°, hold 5 s, down ~30°, hold 5 s (a full frame is logged every ~10 s; tune
   `log_every_n_frames` in `bin\Release\settings.ini` if you want more often).
6. Quit IL-2 normally (the session summary line is written at `xrDestroySession`).

## The log

```
%LOCALAPPDATA%\XR_APILAYER_NOVENDOR_il2_xr_fix\XR_APILAYER_NOVENDOR_il2_xr_fix_Il-2.log
```

It is overwritten every time IL-2 starts, so copy it out before relaunching.

```powershell
notepad "$env:LOCALAPPDATA\XR_APILAYER_NOVENDOR_il2_xr_fix\XR_APILAYER_NOVENDOR_il2_xr_fix_Il-2.log"
```

If the file doesn't exist after running IL-2, the loader didn't load the layer: check
`scripts\Set-LayerEnabled.ps1` says `ON`, and that `bin\Release` still has the DLL and JSON.

### Reading it

Conventions: OpenXR axes (+X right, +Y up, −Z forward), positions in mm, angles in degrees.
`yaw` + = turned left, `pitch` + = up, `roll` + = right side raised. FOV `hCenter`/`vCenter` = the off-axis centre
of the frustum ((L+R)/2, (U+D)/2).

| Line | Meaning |
|---|---|
| `Application:` / `Using OpenXR runtime:` / `Using OpenXR system:` | Who's talking (app will be OpenComposite's name, runtime SteamVR) |
| `xrEnumerateViewConfigurationViews` | Recommended per-eye resolution |
| `xrCreateReferenceSpace` / `xrCreateSwapchain` | Spaces and swapchains the app creates (named `LOCAL#0`, `#1 ...`) |
| `xrLocateViews ... given:` | Per-eye pose + FOV the runtime handed the app, in the app's space |
| `RUNTIME eye-in-head:` | Per-eye pose + FOV relative to the head (the layer's own VIEW-space query). **Non-zero yaw/pitch/roll here = canted views** |
| `RUNTIME eye-pair:` | Angle between the eyes, pitch/roll difference, vertical FOV-centre difference L−R |
| `SUBMITTED (layer space)` / `SUBMITTED: fov` / `SUBMITTED image:` | What the app sent in `xrEndFrame`: pose, FOV, swapchain, image rect |
| `SUBMITTED eye-in-head:` | Submitted pose re-expressed relative to the head |
| `submitted-vs-given` | Did the app submit exactly what `xrLocateViews` gave it |
| `submitted-vs-RUNTIME ... <-- MISMATCH` | Submitted pose/FOV differs from the runtime's by more than `mismatch_threshold_deg` |
| `xrDestroySession ... Max submitted-vs-runtime mismatch` | Session summary |

Caveat: IL-2 speaks OpenVR to OpenComposite; this layer sits between OpenComposite and SteamVR. OpenComposite
normally submits the poses it located itself, so `submitted-vs-RUNTIME` can be ~0 even if IL-2 renders each eye with
the wrong orientation internally. The key evidence is therefore the `RUNTIME eye-in-head` / `eye-pair` lines (are the
Steam Frame's views canted or vertically asymmetric?), plus whatever differs in the submitted FOV / image rects.

## Step 2 — correction test protocol

All in `bin\Release\settings.ini`. Restart IL-2 after changing `fov_mode`; the two offsets are live.
Each run, check the log has a `fov_mode=... reshapes the FOV given to the app` block (it shows runtime vs given FOV
and the pixel cost).

| Run | Setting | What it tells us |
|---|---|---|
| 0 | `fov_mode=off`, offsets 0 | Baseline (as today) |
| 1 | `fov_mode=A` | Fixes the vertical double image → IL-2 uses one frustum for both eyes |
| 2 | `fov_mode=B` | Fixes vertical double image **and** the one-eye pitch squeeze → IL-2 ignores the vertical off-centre |
| 3 | `fov_mode=C` | Also fixes fishbowl → IL-2 ignores all off-centre. Then try `or_ipd` back at your real IPD (back up `data\startup.cfg` first) |
| 5 | `fov_mode=D` | A plus mirror-image sideways edges (~2% pixels). If the head-pitch skew or the need for `or_ipd` touch-ups goes away, IL-2 also mirrors the horizontal frustum |
| 4 | best mode + offsets | Fine-tune: in the cockpit, look at the gunsight; adjust `right_vertical_offset_deg` in ±0.05 steps and save until the reticle fuses |

If a mode makes no visible difference at all, IL-2 is actually reading the FOV it is given, and the problem is elsewhere:
say so and keep the log.

B and C render ~20% / ~41% more pixels at the same resolution, so they look slightly softer. To compare like-for-like,
raise SteamVR's per-app render resolution for IL-2 by that amount (or accept the softness while testing).

## Packaging and releasing

```powershell
powershell -ExecutionPolicy Bypass -File scripts\Package-Release.ps1
```
builds `dist\IL2-XR-Fix-<version>.zip` (+ `.sha256`) from `bin\Release` and `packaging\`. The version comes from
`VersionString` in `layer\layer.h`. The zip contains the DLL, its manifest, `packaging\settings.ini` (release defaults:
`fov_mode=A`, light logging), `Install.bat`/`Uninstall.bat` and the license files.

`Install.bat` copies everything to `%LOCALAPPDATA%\Programs\IL2-XR-Fix`, keeps an existing `settings.ini`, and
registers that copy under HKCU (replacing any other registration of this layer, such as a development build in `bin\Release`).

GitHub Actions (`.github/workflows/build.yml`) builds and tests every push. To publish a release: bump `VersionString`,
commit, then push a matching tag (`git tag v1.0.1; git push origin v1.0.1`). The workflow checks that the tag matches
`VersionString` and attaches the zip and its SHA256 to a new GitHub Release.
