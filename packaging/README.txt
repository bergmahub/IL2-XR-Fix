IL2-XR-Fix
==========

Fixes vertical double vision (reticle won't fuse, "cross-eyed" feeling) in IL-2 Sturmovik: Great Battles in VR on
headsets whose eyes have slightly different vertical fields of view (e.g. Valve Steam Frame).
Unofficial; not affiliated with 1C Game Studios, Jetcat Games or Valve. Does not modify any game files.

Requires: IL-2 running in VR through OpenComposite (OpenVR -> OpenXR). Windows 64-bit.

STEP 1 - MAKE IL-2 USE OPENCOMPOSITE (skip if you already have)
  1. Download OpenComposite's 64-bit openvr_api.dll:
       https://znix.xyz/OpenComposite/download.php?arch=x64&branch=openxr
     (project page: https://gitlab.com/znixian/OpenOVR)
  2. Open IL-2's game folder:
       <Steam library>\steamapps\common\IL-2 Sturmovik Battle of Stalingrad\bin\game
     (Steam: right-click IL-2 > Manage > Browse local files, then open bin\game)
  3. Rename the existing openvr_api.dll to openvr_api.dll.original (your backup).
  4. Copy the downloaded openvr_api.dll into that folder.
  5. Make sure an OpenXR runtime is set (SteamVR: Settings > OpenXR > Set SteamVR as OpenXR Runtime).
  After an IL-2 update or Steam "Verify integrity of game files", the original DLL may come back: repeat 3-4.
  To undo: delete OpenComposite's openvr_api.dll and rename openvr_api.dll.original back to openvr_api.dll.

STEP 2 - INSTALL IL2-XR-FIX
  Unzip everything, then double-click Install.bat.
  It copies the layer to %LOCALAPPDATA%\Programs\IL2-XR-Fix and registers it for your Windows user only
  (HKCU\Software\Khronos\OpenXR\1\ApiLayers\Implicit). No admin rights needed. Re-run it to upgrade.

CHECK IT WORKS
  After starting IL-2 in VR, open
    %LOCALAPPDATA%\XR_APILAYER_NOVENDOR_il2_xr_fix\XR_APILAYER_NOVENDOR_il2_xr_fix_Il-2.log
  and look for "fov_mode=equal_vertical reshapes the FOV given to the app".

TURN OFF / UNINSTALL
  Off:    set enabled=0 in %LOCALAPPDATA%\Programs\IL2-XR-Fix\settings.ini, restart IL-2.
  Remove: double-click Uninstall.bat (here or in %LOCALAPPDATA%\Programs\IL2-XR-Fix).

More information, source code and issue reports: see the project's GitHub page.
License: MIT (LICENSE). Third-party notices: THIRD_PARTY.
