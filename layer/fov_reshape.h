// IL2-XR-Fix: FOV reshaping used by the step 2 correction (header-only so tests use the same code).
#pragma once

#include <algorithm>
#include <cctype>
#include <string>

#include <openxr/openxr.h>

namespace il2xrfix {

    enum class FovMode { Off, EqualVertical, SymmetricVertical, Symmetric, EqualMirrored };

    inline const char* FovModeName(FovMode m) {
        switch (m) {
        case FovMode::EqualVertical:
            return "equal_vertical";
        case FovMode::SymmetricVertical:
            return "symmetric_vertical";
        case FovMode::Symmetric:
            return "symmetric";
        case FovMode::EqualMirrored:
            return "equal_mirrored";
        default:
            return "off";
        }
    }

    inline FovMode ParseFovMode(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        if (s == "a" || s == "equal_vertical")
            return FovMode::EqualVertical;
        if (s == "b" || s == "symmetric_vertical")
            return FovMode::SymmetricVertical;
        if (s == "c" || s == "symmetric")
            return FovMode::Symmetric;
        if (s == "d" || s == "equal_mirrored")
            return FovMode::EqualMirrored;
        return FovMode::Off;
    }

    // Reshape the stereo FOV pair the app will render with (and that OpenComposite then submits).
    // Every mode only ever enlarges a frustum, so nothing the runtime wants displayed is lost.
    inline void ReshapeFov(FovMode mode, XrFovf& l, XrFovf& r) {
        switch (mode) {
        // D = A plus horizontally mirror-image eyes: in case IL-2 also derives one eye's horizontal frustum by
        // mirroring the other's. Outer (temporal) and inner (nasal) edges become equal across the eyes.
        case FovMode::EqualMirrored: {
            const float outer = std::max(-l.angleLeft, r.angleRight);
            const float inner = std::max(l.angleRight, -r.angleLeft);
            l.angleLeft = -outer;
            l.angleRight = inner;
            r.angleLeft = -inner;
            r.angleRight = outer;
        }
            [[fallthrough]];
        case FovMode::EqualVertical: {
            const float up = std::max(l.angleUp, r.angleUp);
            const float down = std::min(l.angleDown, r.angleDown);
            l.angleUp = r.angleUp = up;
            l.angleDown = r.angleDown = down;
            break;
        }
        // Run 2 showed IL-2 uses one vertical frustum for both eyes, so B and C keep both eyes identical too.
        case FovMode::Symmetric: {
            const float h = std::max({-l.angleLeft, l.angleRight, -r.angleLeft, r.angleRight});
            l.angleLeft = r.angleLeft = -h;
            l.angleRight = r.angleRight = h;
        }
            [[fallthrough]];
        case FovMode::SymmetricVertical: {
            const float v = std::max({l.angleUp, -l.angleDown, r.angleUp, -r.angleDown});
            l.angleUp = r.angleUp = v;
            l.angleDown = r.angleDown = -v;
            break;
        }
        default:
            break;
        }
    }

} // namespace il2xrfix
