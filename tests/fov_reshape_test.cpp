// Checks the step 2 FOV reshaping against the Steam Frame values logged in run 1 (docs/FINDINGS.md).
#include <cmath>
#include <cstdio>
#include <cstring>

#include "fov_reshape.h"

using namespace il2xrfix;

static int g_failures = 0;
static const float kDeg = 3.14159265f / 180.f;

static void Check(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) g_failures++;
}
static bool Near(float a, float b) { return std::abs(a - b) < 1e-4f; }
static XrFovf Fov(float l, float r, float u, float d) { return {l * kDeg, r * kDeg, u * kDeg, d * kDeg}; }
static bool Contains(const XrFovf& outer, const XrFovf& inner) {
    return outer.angleLeft <= inner.angleLeft + 1e-6f && outer.angleRight >= inner.angleRight - 1e-6f &&
           outer.angleUp >= inner.angleUp - 1e-6f && outer.angleDown <= inner.angleDown + 1e-6f;
}
static float Area(const XrFovf& f) {
    return (std::tan(f.angleRight) - std::tan(f.angleLeft)) * (std::tan(f.angleUp) - std::tan(f.angleDown));
}

int main() {
    const XrFovf L0 = Fov(-59.038f, 50.451f, 49.293f, -60.209f);
    const XrFovf R0 = Fov(-50.102f, 59.417f, 49.854f, -59.614f);

    for (FovMode m : {FovMode::Off, FovMode::EqualVertical, FovMode::SymmetricVertical, FovMode::Symmetric,
                       FovMode::EqualMirrored}) {
        XrFovf l = L0, r = R0;
        ReshapeFov(m, l, r);
        std::printf("\n-- %s: L (%.3f %.3f %.3f %.3f) x%.3f px | R (%.3f %.3f %.3f %.3f) x%.3f px\n", FovModeName(m),
                    l.angleLeft / kDeg, l.angleRight / kDeg, l.angleUp / kDeg, l.angleDown / kDeg, Area(l) / Area(L0),
                    r.angleLeft / kDeg, r.angleRight / kDeg, r.angleUp / kDeg, r.angleDown / kDeg, Area(r) / Area(R0));
        Check(Contains(l, L0) && Contains(r, R0), "never crops the runtime frustum");
        Check(ParseFovMode(FovModeName(m)) == m, "name round-trips through ParseFovMode");
        switch (m) {
        case FovMode::Off:
            Check(std::memcmp(&l, &L0, sizeof l) == 0 && std::memcmp(&r, &R0, sizeof r) == 0, "off leaves FOV untouched");
            break;
        case FovMode::EqualVertical:
            Check(Near(l.angleUp, r.angleUp) && Near(l.angleDown, r.angleDown), "both eyes share vertical extents");
            Check(Near(l.angleLeft, L0.angleLeft) && Near(r.angleRight, R0.angleRight), "horizontal untouched");
            break;
        case FovMode::SymmetricVertical:
            Check(Near(l.angleUp, -l.angleDown) && Near(r.angleUp, -r.angleDown), "vertical centre = 0 for each eye");
            Check(Near(l.angleUp, r.angleUp) && Near(l.angleDown, r.angleDown), "both eyes share vertical extents");
            Check(Near(l.angleLeft, L0.angleLeft) && Near(r.angleRight, R0.angleRight), "horizontal untouched");
            break;
        case FovMode::Symmetric:
            Check(Near(l.angleUp, -l.angleDown) && Near(r.angleUp, -r.angleDown), "vertical centre = 0 for each eye");
            Check(Near(l.angleLeft, -l.angleRight) && Near(r.angleLeft, -r.angleRight), "horizontal centre = 0 for each eye");
            Check(std::memcmp(&l, &r, sizeof l) == 0, "both eyes get the identical frustum");
            break;
        case FovMode::EqualMirrored:
            Check(Near(l.angleUp, r.angleUp) && Near(l.angleDown, r.angleDown), "both eyes share vertical extents");
            Check(Near(l.angleLeft, -r.angleRight) && Near(l.angleRight, -r.angleLeft), "eyes are horizontal mirror images");
            Check(Near(l.angleUp, R0.angleUp) && Near(l.angleDown, L0.angleDown), "vertical identical to mode A");
            break;
        }
    }
    Check(ParseFovMode("A") == FovMode::EqualVertical && ParseFovMode("b") == FovMode::SymmetricVertical &&
              ParseFovMode("C") == FovMode::Symmetric && ParseFovMode("d") == FovMode::EqualMirrored && ParseFovMode("nonsense") == FovMode::Off,
          "letters A/B/C/D accepted, unknown -> off");

    std::printf("\n%s (%d failure(s))\n", g_failures ? "FAILED" : "ALL PASSED", g_failures);
    return g_failures ? 1 : 0;
}
