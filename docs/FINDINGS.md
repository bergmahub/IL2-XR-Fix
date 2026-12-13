# Findings

## Run 1 — 2026-11-28, logging layer 0.1.0, Steam Frame + SteamVR/OpenXR 2.18.4, OpenComposite 1.0.1539

Log: `%LOCALAPPDATA%\XR_APILAYER_NOVENDOR_il2_xr_fix\XR_APILAYER_NOVENDOR_il2_xr_fix_Il-2.log` (11,389 frames).

### What SteamVR reports for the Steam Frame (constant for the whole session)
| | L | R | U | D | hCenter | vCenter |
|---|---|---|---|---|---|---|
| Left eye | −59.038° | +50.451° | +49.293° | −60.209° | −4.294° | **−5.458°** |
| Right eye | −50.102° | +59.417° | +49.854° | −59.614° | +4.658° | **−4.880°** |

- **Views are parallel**: 0.000° rotation of each eye relative to the head, 0.000° between the eyes
  (the occasional 0.04–0.06° is float rounding in the angle formula). **Canting is ruled out.**
- **The FOV is strongly asymmetric**: each frustum is off-centre by about 4.5° horizontally (towards the nose)
  and about 5° downwards. The two eyes' vertical centres also differ: **L − R = −0.578°**.
- Eye separation reported by the runtime: **54.87 mm** (IL-2's `or_ipd = 0.06403`, i.e. 64 mm).
- Recommended resolution 3800×3800 per eye; OpenComposite uses one 3800×3800 swapchain per eye, full-image rects.

### What OpenComposite submits
- Exactly the pose and FOV it got from `xrLocateViews` (`submitted-vs-given` = 0 every frame). STAGE space, one projection layer, no depth.
- The `submitted-vs-RUNTIME` "mismatches" are just pose prediction (OpenComposite locates earlier than the layer re-locates);
  the 24° maximum is a hitch during loading. Not a real problem. The 0.01° threshold was too tight.

### What that means
At the OpenXR level everything is correct and consistent, so the error has to be inside IL-2: in how it turns
OpenComposite's per-eye projection (GetProjectionRaw / GetProjectionMatrix) into its own camera.
The symptoms fit **IL-2 assuming a symmetric (centred) frustum**, or one frustum shared by both eyes:
- vertical double vision ≈ the 0.58° vertical-centre difference between the eyes (vertical fusion tolerance is far below that);
- the one-eye "squeeze when pitching" and the fishbowl ≈ rendering with a ~5° wrong vertical (and ~4.5° wrong horizontal)
  frustum offset that the compositor then displays as if it were correct;
- the in-game IPD "fixing" horizontal alignment ≈ the IPD compensating for the ignored ~4.5° horizontal offsets.

### Revised plan for step 2
Not the "parallel projection" mode (no canting to undo). Instead, change the FOV in `xrLocateViews` to a shape IL-2
renders correctly. OpenComposite then submits that same FOV, so the compositor displays it correctly. Modes for A/B
testing in settings.ini:
- **A — equal vertical**: both eyes get the same vertical extents (U = max, D = min of the two). Tests the shared-frustum theory.
- **B — symmetric vertical**: each eye U = −D = max(|U|, |D|).
- **C — fully symmetric**: B plus L = −R = max(|L|, |R|). If this fixes things, `or_ipd` should go back to the real IPD.
- Cost: more pixels rendered for the same sharpness (see below: about 1% for A, up to 39% for C).

## Step 2 built (layer 0.2.0)
`fov_mode` (off / A / B / C) and live `left/right_vertical_offset_deg` in `bin\Release\settings.ini`;
test protocol in DEVELOPING.md. Pixel cost with the Steam Frame's FOV (unit-tested): A ×1.01, B ×1.19, C ×1.39.

## Run 2 — 2026-11-28, fov_mode=A (equal_vertical), 15,369 frames
- Given FOV: both eyes U = +49.854°, D = −60.209° (vertical centre −5.177° for both). OpenComposite submitted exactly that (FOV mismatch 0.0000°).
- **Result: the cross-eyed feeling is gone and the reticle fuses vertically.** A slight fishbowl remains.
- Conclusion: **IL-2 renders both eyes with one shared vertical frustum.** With the Steam Frame's 0.58° per-eye
  vertical difference, that produced the vertical double image. Pixel cost: about 1%.
- Change: modes B and C now also keep both eyes identical (B: ±60.209° vertical for both eyes, ×1.20 pixels;
  C: additionally ±59.417° horizontal for both, ×1.41 pixels), so they build on A instead of undoing it.
- Next: B, then C, to see whether the remaining fishbowl comes from IL-2 also ignoring the off-centre position of the frustum.

## Run 3 — 2026-11-28, fov_mode=B (symmetric_vertical, both eyes ±60.209°), 13,075 frames
- Applied as intended (vertical centre 0° for both eyes; OpenComposite submitted it unchanged; swapchain still 3800×3800).
- **Result: no real improvement to the slight distortion on head movement, and visibly softer** (×1.20 area at the same resolution).
- Conclusion: IL-2 handles the frustum's off-centre position correctly; the only defect was the shared vertical
  frustum, which mode A fixes. By the same logic C (horizontal centring, ×1.41 pixels) is not expected to help, so it is skipped.
- **Settled setting: `fov_mode=A`** (set back in `bin\Release\settings.ini`).
- Remaining slight fishbowl: the leading candidate is the IPD mismatch. The runtime places the eyes 54.87 mm apart,
  while IL-2 renders with `or_ipd = 0.06403` (64 mm). That value was chosen to fix horizontal alignment *before*
  the vertical fix; worth re-testing now (see DEVELOPING.md).

## IPD — 2026-11-28
- The Frame's physical IPD adjustment reads **64 mm** (the user's measured IPD), but SteamVR/OpenXR reports the eyes
  **54.87 mm** apart (= 64 × 0.857). Unknown whether that is intentional in Valve's driver.
- Added `ipd_override_mm` (layer 0.3.0): re-spaces the eyes in every `xrLocateViews` result to the given separation,
  about their midpoint, along the eye-to-eye line. Positions only. OpenComposite then reports that IPD to IL-2 and
  submits matching poses, so SteamVR's compositor uses the same geometry. Unit-tested on run 1's STAGE-space eye positions.
- Next run: `fov_mode=A`, `ipd_override_mm=64`; IL-2 `or_ipd` once as is (0.06403) and once at 0.064 or removed.

## Run 4 — 2026-11-28, fov_mode=A + ipd_override_mm=64, 22,491 frames — override removed
- SteamVR reported **63.94 mm** this time, so the override changed almost nothing (63.94 → 64.00 mm).
- SteamVR's reported eye separation **varies between sessions**: 54.87 mm (run 1), 53.33 mm (mode A),
  63.94 mm (mode B), 63.94 mm (this run). It now matches the Frame's 64 mm dial. The ~54 mm sessions are unexplained
  (possibly the dial position, or SteamVR not having read it yet at startup). Check the `IPD=` value in the log if
  stereo ever feels off again.
- User result: no visible difference to the slight skew when pitching the head; the reticle needed a small `or_ipd`
  touch-up, probably because SteamVR's IPD had changed from the mode A session rather than because of the override.
- **Decision: `ipd_override_mm` removed** (layer 0.3.1). Settled configuration: `fov_mode=A`, offsets 0.
- Still open: the slight skew/squeeze when pitching the head. Not caused by off-centre frustum handling (B didn't
  help) nor by IPD.

## Mode D added — 2026-11-28 (layer 0.4.0)
- Canting re-checked on all saved logs: each eye's rotation relative to the head is 0.000° (yaw/pitch/roll) in every run.
  The "canted displays" bug reported for other games (Pimax etc.) does not apply to the Steam Frame.
- Hypothesis for the residual pitch skew / repeated `or_ipd` touch-ups: IL-2 may also build one eye's horizontal frustum
  by mirroring the other's. The Steam Frame's eyes are ~0.35° off mirror-symmetric
  (L −59.038/+50.451°, R −50.102/+59.417°).
- `fov_mode=D` (equal_mirrored) = A plus mirror-image horizontal edges: both eyes outer 59.417°, inner 50.451°;
  vertical as A. Cost ×1.02 pixels. Next run: D, with `or_ipd` back where it was for the mode A run.

## Run 5 — 2026-11-28, fov_mode=D (equal_mirrored)
- Applied as intended (both eyes outer 59.417°, inner 50.451°, vertical as A).
- **Result: no real improvement over A.** IL-2 handles the horizontal per-eye frustums correctly.
- SteamVR reported **67.29 mm** eye separation this session (sessions so far: 54.87, 53.33, 63.94, 63.94, 67.29 mm).

## Conclusion
- **Fix: `fov_mode=A`** (now also the default in `layer/settings.ini`). IL-2 renders both eyes with one shared
  vertical frustum; giving both eyes the same top/bottom edges removes the vertical double image. Cost ≈ 1% pixels.
- Ruled out: canted views (none on the Steam Frame), off-centre frustum handling (B, C logic), horizontal mirroring (D),
  IPD override (removed).
- Open: a very slight skew when pitching the head, cause unknown. SteamVR's reported eye separation varies between
  sessions (53–67 mm) while the Frame's dial reads 64 mm; that may explain the occasional `or_ipd` touch-ups and is
  worth raising with Valve/SteamVR, since the layer can't tell which value is right.

## Run 6: 2026-12-13, IL-2 Update 8.002, fov_mode=off, 39,773 frames, SteamVR/OpenXR 2.19.7
- Update 8.002's notes say it fixed "a mismatch between the viewing directions of the left and right eyes on
  certain VR headsets". OpenComposite's `openvr_api.dll` survived the update.
- Layer installed (v1.0.0) with `fov_mode=off`, so it only logged. The runtime FOV is unchanged: vertical centre
  L−R = −0.578°, views parallel. SteamVR reported 64.30 mm eye separation.
- **Result: the reticle fuses and there is no cross-eyed feeling without the correction.** IL-2 8.002 now handles
  per-eye vertical frustums itself, so the layer is no longer needed on 8.002 or later.
- This can't be seen in the log: OpenComposite submits the runtime FOV whatever the game rendered. The test is
  visual only.
