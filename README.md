# IL2-XR-Fix

Fixes **vertical double vision** (the gunsight reticle won't fuse, a "cross-eyed" feeling) in
**IL-2 Sturmovik: Great Battles** in VR on headsets whose two eyes have slightly different vertical fields of view,
for example the **Valve Steam Frame**.

It is a small OpenXR API layer. It does not modify any game files.

> Unofficial. Not affiliated with or endorsed by 1C Game Studios, Jetcat Games or Valve.

> **Update: IL-2 8.002 fixes this in the game itself.** Update 8.002 says it fixed "a mismatch between the viewing
> directions of the left and right eyes on certain VR headsets". Tested on a Steam Frame through OpenComposite on
> 2026-12-13: with the layer's correction off, the reticle fuses and the cross-eyed feeling is gone. **If you are on
> IL-2 8.002 or later you don't need this layer.** Run `Uninstall.bat`, or set `fov_mode=off` in `settings.ini`.
> It is only useful on older IL-2 versions.

## Requirements

- Windows 10/11, 64-bit.
- IL-2 running in VR through **[OpenComposite](https://gitlab.com/znixian/OpenOVR)** (OpenVR → OpenXR).
  The layer is an OpenXR layer: with IL-2's native SteamVR/OpenVR path it is simply never loaded.
  Setting up OpenComposite is step 1 of the install below (one DLL swap in the game folder).
- Any OpenXR runtime (tested with SteamVR as the OpenXR runtime).

## Install

### Step 1: make IL-2 use OpenComposite (skip if you already have)

IL-2 talks OpenVR. OpenComposite is a drop-in `openvr_api.dll` that translates it to OpenXR, which this fix needs.

1. Download OpenComposite's 64-bit DLL:
   <https://znix.xyz/OpenComposite/download.php?arch=x64&branch=openxr> (from the
   [OpenComposite project](https://gitlab.com/znixian/OpenOVR)). You get a file named `openvr_api.dll`.
2. Open IL-2's game folder:
   `<Steam library>\steamapps\common\IL-2 Sturmovik Battle of Stalingrad\bin\game`
   (in Steam: right-click IL-2 → Manage → Browse local files, then open `bin\game`).
3. Rename the existing `openvr_api.dll` there to **`openvr_api.dll.original`** (this is your backup).
4. Copy the downloaded OpenComposite `openvr_api.dll` into that folder.
5. Make sure your OpenXR runtime is set. For SteamVR: SteamVR → Settings → OpenXR → *Set SteamVR as OpenXR Runtime*.

**After an IL-2 update** (or Steam's *Verify integrity of game files*), the original DLL may come back.
If the fix stops working, repeat steps 3–4.

**To go back to plain SteamVR:** delete OpenComposite's `openvr_api.dll` and rename `openvr_api.dll.original` back
to `openvr_api.dll`.

### Step 2: install IL2-XR-Fix

1. Download `IL2-XR-Fix-<version>.zip` from [Releases](../../releases) and unzip it anywhere.
2. Double-click **`Install.bat`**.
   - It copies the layer to `%LOCALAPPDATA%\Programs\IL2-XR-Fix` and registers it for your Windows user only
     (`HKCU\Software\Khronos\OpenXR\1\ApiLayers\Implicit`). No admin rights needed.
3. Start IL-2 in VR as usual.

To check it's working, open the log (see below) and look for `fov_mode=equal_vertical reshapes the FOV given to the app`.

## Uninstall / turn off

- **Remove:** double-click `Uninstall.bat` (in the zip, or in `%LOCALAPPDATA%\Programs\IL2-XR-Fix`).
  It removes the registry entry and the installed files.
- **Turn off without removing:** set `enabled=0` in `%LOCALAPPDATA%\Programs\IL2-XR-Fix\settings.ini`, then restart IL-2.

## What it does

IL-2 renders both eyes with **one shared vertical frustum**. Some headsets report slightly different top/bottom
field-of-view edges per eye. On the Steam Frame they differ by 0.58°, far more than the eyes can fuse vertically, so the
two images end up vertically offset.

The layer gives both eyes the **same** top and bottom edges: the union of the two, so nothing is cropped. OpenComposite
passes that same FOV back to the runtime, so the compositor displays exactly what IL-2 rendered. Cost: about 1% more
pixels for the same resolution.

On a headset whose eyes already share the same vertical edges, the layer changes nothing.

Details and the measurements behind this: [docs/FINDINGS.md](docs/FINDINGS.md).

## Settings and log

- Settings: `%LOCALAPPDATA%\Programs\IL2-XR-Fix\settings.ini` (read when IL-2 starts; comments explain each value).
  The layer only acts in `Il-2.exe`.
- Log: `%LOCALAPPDATA%\XR_APILAYER_NOVENDOR_il2_xr_fix\XR_APILAYER_NOVENDOR_il2_xr_fix_Il-2.log` (overwritten each launch).
  If you report a problem, please attach it.

## Known limitations

- Tested on the Valve Steam Frame with SteamVR. Other headsets with the same symptom (reports exist for Bigscreen
  Beyond 2e and Vive Pro 2) may benefit, but are untested. Feedback welcome.
- A very slight distortion when pitching the head may remain; its cause is not known.
- The DLL is not code-signed, so some antivirus software may flag it. The release zips are built from this source by
  GitHub Actions ([workflow](.github/workflows/build.yml)).

## Building from source

See [docs/DEVELOPING.md](docs/DEVELOPING.md).

## Credits and license

MIT, see [LICENSE](LICENSE). Built on Matthieu Bucchianeri's
[OpenXR-Layer-Template](https://github.com/mbucchia/OpenXR-Layer-Template). Third-party notices (Khronos OpenXR SDK,
Microsoft OpenXR-MixedReality, fmt): [THIRD_PARTY](THIRD_PARTY).
