> Original problem statement and plan from the start of the project (kept for reference; see FINDINGS.md for what was actually found).

# IL-2 Steam Frame fix — OpenXR API layer

## System
- Windows 11, AMD Ryzen 7 7800X3D, NVIDIA RTX 4090
- Visual Studio 2022 Community (Desktop development with C++, includes CMake), Git for Windows
- Headset: Valve Steam Frame, streaming to SteamVR via the included wireless adapter
- SteamVR is set as the OpenXR runtime

## Game setup
- IL-2 Sturmovik: Great Battles (Steam version)
  - Install path: `C:\Program Files (x86)\Steam\steamapps\common\IL-2 Sturmovik Battle of Stalingrad`
- Runs through OpenComposite (per-game install):
  - `bin\game\openvr_api.dll` = OpenComposite 64-bit DLL
  - Original SteamVR DLL saved as `bin\game\openvr_api.dll.original`
- OpenXR Toolkit is installed but disabled (Companion app)

## Problem (IL-2 only — other VR games are fine)
- Slight **vertical** double vision between left and right eye images (gunsight reticle doesn't fuse vertically)
- "Fishbowl" feeling when moving the head
- With **one eye closed**, pitching the head up/down causes a slight horizontal squeeze/stretch of perspective
- IL-2's in-game IPD adjustment fixes horizontal alignment only (`or_ipd = 0.06403` in `data\startup.cfg`)

## Already tried (no fix)
- Steam Frame eye tracking off
- OpenXR Toolkit field of view (advanced, per-eye) — only adjusts horizontally by squeezing FOV
- SteamVR world scale (only changes scale)
- Same symptom reported by Bigscreen Beyond 2e and Vive Pro 2 owners on the IL-2 forums; no community fix exists

## Hypothesis
IL-2's VR renderer ignores the Steam Frame's per-eye view orientation (canted / non-parallel views) and/or asymmetric per-eye FOV, so each eye is rendered from a slightly wrong direction and the compositor displays it distorted.

## Plan
1. **Logging-only OpenXR API layer** (base: mbucchia's OpenXR layer template). Log per eye:
   - `xrLocateViews` output: pose (position + orientation relative to head/view space) and FOV angles
   - Projection views submitted by the app in `xrEndFrame`: pose and FOV
   - Swapchain sizes / image rects
   Goal: confirm whether views are canted and whether IL-2 submits poses/FOVs that differ from what it was given.
2. **Correction layer**, if confirmed:
   - "Parallel projection" mode: give the app parallel (head-aligned) view poses with an enlarged FOV covering both eyes' real frustums, then submit correct poses/FOVs to the runtime
   - Optional per-eye vertical FOV offset, read from an `.ini` file so it can be tuned without rebuilding
3. Tune in the headset; iterate.

## Constraints
- Do not modify IL-2 game files beyond the OpenComposite DLL swap
- Register the layer as an implicit layer under **HKCU only** (`HKCU\Software\Khronos\OpenXR\1\ApiLayers\Implicit`), easy to disable/remove
- Keep a simple on/off switch (registry value or ini flag)
- Back up any file before changing it
