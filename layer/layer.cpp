// MIT License
//
// IL2-XR-Fix — logging-only OpenXR API layer (step 1).
//
// Based on https://github.com/mbucchia/OpenXR-Layer-Template.
// Copyright(c) 2022-2023 Matthieu Bucchianeri
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this softwareand associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright noticeand this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

// Step 2 correction (all off by default; see settings.ini):
//  - fov_mode: reshape the per-eye FOV returned by xrLocateViews (equal_vertical / symmetric_vertical / symmetric),
//    so IL-2 renders a frustum it handles correctly; OpenComposite submits that same FOV, so the compositor
//    displays it correctly.
//  - left/right_vertical_offset_deg: shift the FOV submitted in xrEndFrame per eye, i.e. move where that eye's
//    image is displayed. Live-reloaded.
//
// With everything off, the layer modifies no OpenXR call. It observes and logs:
//  - what the runtime reports for each eye (pose relative to the head, FOV), via xrLocateViews in VIEW space;
//  - what the application was given by its own xrLocateViews calls;
//  - what the application submits in xrEndFrame (pose, FOV, swapchain, image rect), re-expressed relative to the
//    head at the frame's display time, and how far that is from what the runtime reported.
//
// Note: IL-2 talks OpenVR to OpenComposite, and OpenComposite is the actual OpenXR "application" seen here.

#include "pch.h"

#include "layer.h"
#include <log.h>
#include <util.h>
#include "fov_reshape.h"

namespace openxr_api_layer {

    using namespace log;

    const std::vector<std::pair<std::string, uint32_t>> advertisedExtensions = {};
    const std::vector<std::string> blockedExtensions = {};
    const std::vector<std::string> implicitExtensions = {};

    using namespace il2xrfix;

    namespace {

        // ---------------------------------------------------------------------------------------------------------
        // Small math helpers (OpenXR convention: +X right, +Y up, -Z forward).
        // ---------------------------------------------------------------------------------------------------------

        constexpr float kRadToDeg = 57.29577951308232f;

        XrVector3f Add(const XrVector3f& a, const XrVector3f& b) {
            return {a.x + b.x, a.y + b.y, a.z + b.z};
        }
        XrVector3f Sub(const XrVector3f& a, const XrVector3f& b) {
            return {a.x - b.x, a.y - b.y, a.z - b.z};
        }
        XrVector3f Scale(const XrVector3f& a, float s) {
            return {a.x * s, a.y * s, a.z * s};
        }
        XrVector3f Cross(const XrVector3f& a, const XrVector3f& b) {
            return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
        }
        float Length(const XrVector3f& a) {
            return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
        }

        XrQuaternionf Mul(const XrQuaternionf& a, const XrQuaternionf& b) {
            return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                    a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                    a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
                    a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
        }
        XrQuaternionf Conj(const XrQuaternionf& q) {
            return {-q.x, -q.y, -q.z, q.w};
        }
        XrVector3f Rotate(const XrQuaternionf& q, const XrVector3f& v) {
            const XrVector3f u{q.x, q.y, q.z};
            const XrVector3f t = Scale(Cross(u, v), 2.f);
            return Add(Add(v, Scale(t, q.w)), Cross(u, t));
        }
        XrPosef Inverse(const XrPosef& p) {
            XrPosef r;
            r.orientation = Conj(p.orientation);
            r.position = Scale(Rotate(r.orientation, p.position), -1.f);
            return r;
        }
        XrPosef Compose(const XrPosef& a, const XrPosef& b) { // a * b (b expressed in a)
            XrPosef r;
            r.orientation = Mul(a.orientation, b.orientation);
            r.position = Add(a.position, Rotate(a.orientation, b.position));
            return r;
        }
        // Pose of 'p' expressed in the frame of 'base'.
        XrPosef Relative(const XrPosef& base, const XrPosef& p) {
            return Compose(Inverse(base), p);
        }
        // Angle (degrees) of the rotation between two orientations.
        // atan2 form: precise near 0 (acos(dot) in float bottoms out at ~0.04 deg).
        float AngleBetween(const XrQuaternionf& a, const XrQuaternionf& b) {
            const XrQuaternionf r = Mul(Conj(a), b);
            const float v = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
            return 2.f * std::atan2(v, std::abs(r.w)) * kRadToDeg;
        }

        struct Euler {
            float yaw;   // + = turned left (rotation about +Y)
            float pitch; // + = looking up
            float roll;  // + = right side raised
        };
        Euler ToEuler(const XrQuaternionf& q) {
            const XrVector3f fwd = Rotate(q, {0, 0, -1});
            const XrVector3f up = Rotate(q, {0, 1, 0});
            const XrVector3f right = Rotate(q, {1, 0, 0});
            Euler e;
            e.yaw = std::atan2(-fwd.x, -fwd.z) * kRadToDeg;
            e.pitch = std::asin(std::clamp(fwd.y, -1.f, 1.f)) * kRadToDeg;
            e.roll = std::atan2(right.y, up.y) * kRadToDeg;
            return e;
        }

        std::string Fmt(const XrPosef& p) {
            const Euler e = ToEuler(p.orientation);
            return fmt::format("pos(mm)=({:+8.2f},{:+8.2f},{:+8.2f}) yaw={:+7.3f} pitch={:+7.3f} roll={:+7.3f} "
                               "q=({:+.5f},{:+.5f},{:+.5f},{:+.5f})",
                               p.position.x * 1000.f,
                               p.position.y * 1000.f,
                               p.position.z * 1000.f,
                               e.yaw,
                               e.pitch,
                               e.roll,
                               p.orientation.x,
                               p.orientation.y,
                               p.orientation.z,
                               p.orientation.w);
        }

        std::string Fmt(const XrFovf& f) {
            const float l = f.angleLeft * kRadToDeg, r = f.angleRight * kRadToDeg;
            const float u = f.angleUp * kRadToDeg, d = f.angleDown * kRadToDeg;
            return fmt::format("fov(deg) L={:+8.3f} R={:+8.3f} U={:+8.3f} D={:+8.3f} | H={:7.3f} V={:7.3f} "
                               "hCenter={:+7.3f} vCenter={:+7.3f}",
                               l,
                               r,
                               u,
                               d,
                               r - l,
                               u - d,
                               (l + r) / 2.f,
                               (u + d) / 2.f);
        }

        float MaxFovDiffDeg(const XrFovf& a, const XrFovf& b) {
            return std::max({std::abs(a.angleLeft - b.angleLeft),
                             std::abs(a.angleRight - b.angleRight),
                             std::abs(a.angleUp - b.angleUp),
                             std::abs(a.angleDown - b.angleDown)}) *
                   kRadToDeg;
        }

        const char* EyeName(uint32_t i) {
            return i == 0 ? "LEFT " : (i == 1 ? "RIGHT" : "EYE? ");
        }

        // Inter-eye summary for a pair of views (independent of the space they were located in).
        void LogEyePair(const char* prefix, const XrPosef& left, const XrPosef& right, const XrFovf& fl, const XrFovf& fr) {
            const XrPosef rightInLeft = Relative(left, right);
            const Euler el = ToEuler(left.orientation), er = ToEuler(right.orientation);
            Log(fmt::format("{}  eye-pair: IPD={:.2f}mm | angle between eyes={:.4f} deg | R-in-L: {} \n",
                            prefix,
                            Length(Sub(right.position, left.position)) * 1000.f,
                            AngleBetween(left.orientation, right.orientation),
                            Fmt(rightInLeft)));
            Log(fmt::format("{}  eye-pair: pitch(L-R)={:+.4f} deg  roll(L-R)={:+.4f} deg  vCenter(L-R)={:+.4f} deg  "
                            "hCenter(L)={:+.3f} hCenter(R)={:+.3f}\n",
                            prefix,
                            el.pitch - er.pitch,
                            el.roll - er.roll,
                            ((fl.angleUp + fl.angleDown) - (fr.angleUp + fr.angleDown)) / 2.f * kRadToDeg,
                            (fl.angleLeft + fl.angleRight) / 2.f * kRadToDeg,
                            (fr.angleLeft + fr.angleRight) / 2.f * kRadToDeg));
        }

        std::string ReferenceSpaceName(XrReferenceSpaceType t) {
            switch (t) {
            case XR_REFERENCE_SPACE_TYPE_VIEW:
                return "VIEW";
            case XR_REFERENCE_SPACE_TYPE_LOCAL:
                return "LOCAL";
            case XR_REFERENCE_SPACE_TYPE_STAGE:
                return "STAGE";
            default:
                return fmt::format("type#{}", (int)t);
            }
        }

        // ---------------------------------------------------------------------------------------------------------
        // Settings (settings.ini next to the DLL).
        // ---------------------------------------------------------------------------------------------------------
        struct Settings {
            bool enabled{true};
            std::string onlyExe{"Il-2.exe"};
            uint32_t detailedFrames{10};
            uint32_t logEveryNFrames{900};
            float mismatchThresholdDeg{0.1f};
            uint32_t maxMismatchLogs{50};
            // Correction (step 2).
            FovMode fovMode{FovMode::Off};
            float leftVerticalOffsetDeg{0.f};  // + = left eye's image displayed higher
            float rightVerticalOffsetDeg{0.f}; // + = right eye's image displayed higher
        };

        Settings LoadSettings(const std::filesystem::path& iniPath) {
            Settings s;
            const std::string ini = iniPath.string();
            auto getInt = [&](const char* key, int def) {
                return (int)GetPrivateProfileIntA("layer", key, def, ini.c_str());
            };
            auto getStr = [&](const char* key, const std::string& def) {
                char buf[512]{};
                GetPrivateProfileStringA("layer", key, def.c_str(), buf, sizeof(buf), ini.c_str());
                return std::string(buf);
            };
            s.enabled = getInt("enabled", 1) != 0;
            s.onlyExe = getStr("only_exe", s.onlyExe);
            s.detailedFrames = (uint32_t)std::max(0, getInt("detailed_frames", (int)s.detailedFrames));
            s.logEveryNFrames = (uint32_t)std::max(0, getInt("log_every_n_frames", (int)s.logEveryNFrames));
            s.mismatchThresholdDeg = (float)std::atof(getStr("mismatch_threshold_deg", "0.1").c_str());
            s.maxMismatchLogs = (uint32_t)std::max(0, getInt("max_mismatch_logs", (int)s.maxMismatchLogs));
            s.fovMode = ParseFovMode(getStr("fov_mode", "off"));
            s.leftVerticalOffsetDeg = (float)std::atof(getStr("left_vertical_offset_deg", "0").c_str());
            s.rightVerticalOffsetDeg = (float)std::atof(getStr("right_vertical_offset_deg", "0").c_str());
            return s;
        }

        std::string ToLower(std::string s) {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            return s;
        }

    } // namespace

    class OpenXrLayer : public openxr_api_layer::OpenXrApi {
      public:
        OpenXrLayer() = default;
        ~OpenXrLayer() = default;

        XrResult xrGetInstanceProcAddr(XrInstance instance, const char* name, PFN_xrVoidFunction* function) override {
            return m_bypassApiLayer ? m_xrGetInstanceProcAddr(instance, name, function)
                                    : OpenXrApi::xrGetInstanceProcAddr(instance, name, function);
        }

        XrResult xrCreateInstance(const XrInstanceCreateInfo* createInfo) override {
            if (createInfo->type != XR_TYPE_INSTANCE_CREATE_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            OpenXrApi::xrCreateInstance(createInfo);

            const auto iniPath = dllHome / "settings.ini";
            m_iniPath = iniPath;
            m_settings = LoadSettings(iniPath);
            m_iniWriteTime = iniWriteTime();

            char exePath[_MAX_PATH]{};
            GetModuleFileNameA(nullptr, exePath, sizeof(exePath));
            const std::string exeName = std::filesystem::path(exePath).filename().string();

            Log(fmt::format("Process: {}\n", exePath));
            Log(fmt::format("Application: {} v{} / engine: {} v{} / API {}\n",
                            createInfo->applicationInfo.applicationName,
                            createInfo->applicationInfo.applicationVersion,
                            createInfo->applicationInfo.engineName,
                            createInfo->applicationInfo.engineVersion,
                            xr::ToString(createInfo->applicationInfo.apiVersion)));
            Log(fmt::format("Settings ({}): enabled={} only_exe='{}' detailed_frames={} log_every_n_frames={} "
                            "mismatch_threshold_deg={} max_mismatch_logs={}\n",
                            std::filesystem::exists(iniPath) ? iniPath.string() : "defaults, no settings.ini",
                            m_settings.enabled,
                            m_settings.onlyExe,
                            m_settings.detailedFrames,
                            m_settings.logEveryNFrames,
                            m_settings.mismatchThresholdDeg,
                            m_settings.maxMismatchLogs));
            Log(fmt::format("Correction: fov_mode={} left_vertical_offset_deg={:+.3f} right_vertical_offset_deg={:+.3f}\n",
                            FovModeName(m_settings.fovMode),
                            m_settings.leftVerticalOffsetDeg,
                            m_settings.rightVerticalOffsetDeg));

            if (!m_settings.enabled) {
                m_bypassApiLayer = true;
                Log("Layer disabled in settings.ini (enabled=0): bypassing.\n");
            } else if (!m_settings.onlyExe.empty() && ToLower(m_settings.onlyExe) != ToLower(exeName)) {
                m_bypassApiLayer = true;
                Log(fmt::format("Process '{}' is not '{}': bypassing.\n", exeName, m_settings.onlyExe));
            }
            if (m_bypassApiLayer) {
                return XR_SUCCESS;
            }

            for (uint32_t i = 0; i < createInfo->enabledApiLayerCount; i++) {
                Log(fmt::format("  App-enabled API layer: {}\n", createInfo->enabledApiLayerNames[i]));
            }
            for (uint32_t i = 0; i < createInfo->enabledExtensionCount; i++) {
                Log(fmt::format("  App-enabled extension: {}\n", createInfo->enabledExtensionNames[i]));
            }

            XrInstanceProperties instanceProperties = {XR_TYPE_INSTANCE_PROPERTIES};
            CHECK_XRCMD(OpenXrApi::xrGetInstanceProperties(GetXrInstance(), &instanceProperties));
            Log(fmt::format("Using OpenXR runtime: {} {}\n",
                            instanceProperties.runtimeName,
                            xr::ToString(instanceProperties.runtimeVersion)));

            return XR_SUCCESS;
        }

        XrResult xrGetSystem(XrInstance instance, const XrSystemGetInfo* getInfo, XrSystemId* systemId) override {
            if (getInfo->type != XR_TYPE_SYSTEM_GET_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            const XrResult result = OpenXrApi::xrGetSystem(instance, getInfo, systemId);
            if (XR_SUCCEEDED(result) && getInfo->formFactor == XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY) {
                if (*systemId != m_systemId) {
                    XrSystemProperties systemProperties{XR_TYPE_SYSTEM_PROPERTIES};
                    CHECK_XRCMD(OpenXrApi::xrGetSystemProperties(instance, *systemId, &systemProperties));
                    Log(fmt::format("Using OpenXR system: {} (vendor {}), max swapchain {}x{}, max layers {}\n",
                                    systemProperties.systemName,
                                    systemProperties.vendorId,
                                    systemProperties.graphicsProperties.maxSwapchainImageWidth,
                                    systemProperties.graphicsProperties.maxSwapchainImageHeight,
                                    systemProperties.graphicsProperties.maxLayerCount));
                }
                m_systemId = *systemId;
            }
            return result;
        }

        XrResult xrEnumerateViewConfigurationViews(XrInstance instance,
                                                   XrSystemId systemId,
                                                   XrViewConfigurationType viewConfigurationType,
                                                   uint32_t viewCapacityInput,
                                                   uint32_t* viewCountOutput,
                                                   XrViewConfigurationView* views) override {
            const XrResult result = OpenXrApi::xrEnumerateViewConfigurationViews(
                instance, systemId, viewConfigurationType, viewCapacityInput, viewCountOutput, views);
            if (XR_SUCCEEDED(result) && views && viewCapacityInput) {
                Log(fmt::format("xrEnumerateViewConfigurationViews({}): {} views\n",
                                xr::ToCString(viewConfigurationType),
                                *viewCountOutput));
                for (uint32_t i = 0; i < *viewCountOutput; i++) {
                    Log(fmt::format("  view[{}]: recommended {}x{} (max {}x{}), samples {} (max {})\n",
                                    i,
                                    views[i].recommendedImageRectWidth,
                                    views[i].recommendedImageRectHeight,
                                    views[i].maxImageRectWidth,
                                    views[i].maxImageRectHeight,
                                    views[i].recommendedSwapchainSampleCount,
                                    views[i].maxSwapchainSampleCount));
                }
            }
            return result;
        }

        XrResult xrCreateSession(XrInstance instance,
                                 const XrSessionCreateInfo* createInfo,
                                 XrSession* session) override {
            if (createInfo->type != XR_TYPE_SESSION_CREATE_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            const XrResult result = OpenXrApi::xrCreateSession(instance, createInfo, session);
            if (XR_SUCCEEDED(result) && createInfo->systemId == m_systemId) {
                std::string graphics = "unknown";
                for (auto* entry = reinterpret_cast<const XrBaseInStructure*>(createInfo->next); entry;
                     entry = entry->next) {
                    graphics = xr::ToCString(entry->type);
                }
                Log(fmt::format("xrCreateSession: session created (graphics binding: {})\n", graphics));

                std::lock_guard lock(m_mutex);
                m_session = *session;
                XrReferenceSpaceCreateInfo viewSpaceInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
                viewSpaceInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
                viewSpaceInfo.poseInReferenceSpace.orientation.w = 1.f;
                if (XR_FAILED(OpenXrApi::xrCreateReferenceSpace(*session, &viewSpaceInfo, &m_viewSpace))) {
                    m_viewSpace = XR_NULL_HANDLE;
                    Log("WARNING: could not create the layer's VIEW reference space; head-relative analysis disabled.\n");
                }
                m_frameIndex = 0;
                m_locateCallsLogged = 0;
                m_mismatchLogs = 0;
                m_maxAngleMismatch[0] = m_maxAngleMismatch[1] = 0.f;
                m_maxFovMismatch[0] = m_maxFovMismatch[1] = 0.f;
            }
            return result;
        }

        XrResult xrDestroySession(XrSession session) override {
            {
                std::lock_guard lock(m_mutex);
                if (session == m_session) {
                    Log(fmt::format("xrDestroySession after {} frames. Max submitted-vs-runtime mismatch: "
                                    "LEFT {:.4f} deg / fov {:.4f} deg, RIGHT {:.4f} deg / fov {:.4f} deg\n",
                                    m_frameIndex,
                                    m_maxAngleMismatch[0],
                                    m_maxFovMismatch[0],
                                    m_maxAngleMismatch[1],
                                    m_maxFovMismatch[1]));
                    if (m_viewSpace != XR_NULL_HANDLE) {
                        OpenXrApi::xrDestroySpace(m_viewSpace);
                        m_viewSpace = XR_NULL_HANDLE;
                    }
                    m_session = XR_NULL_HANDLE;
                    m_spaces.clear();
                    m_swapchains.clear();
                    m_recentLocates.clear();
                }
            }
            return OpenXrApi::xrDestroySession(session);
        }

        XrResult xrBeginSession(XrSession session, const XrSessionBeginInfo* beginInfo) override {
            const XrResult result = OpenXrApi::xrBeginSession(session, beginInfo);
            Log(fmt::format("xrBeginSession: primaryViewConfigurationType={} -> {}\n",
                            xr::ToCString(beginInfo->primaryViewConfigurationType),
                            xr::ToCString(result)));
            return result;
        }

        XrResult xrCreateReferenceSpace(XrSession session,
                                        const XrReferenceSpaceCreateInfo* createInfo,
                                        XrSpace* space) override {
            const XrResult result = OpenXrApi::xrCreateReferenceSpace(session, createInfo, space);
            if (XR_SUCCEEDED(result)) {
                std::lock_guard lock(m_mutex);
                const std::string name =
                    fmt::format("{}#{}", ReferenceSpaceName(createInfo->referenceSpaceType), m_spaces.size());
                m_spaces[*space] = name;
                Log(fmt::format("xrCreateReferenceSpace: {} poseInReferenceSpace: {}\n",
                                name,
                                Fmt(createInfo->poseInReferenceSpace)));
            }
            return result;
        }

        XrResult xrCreateSwapchain(XrSession session,
                                   const XrSwapchainCreateInfo* createInfo,
                                   XrSwapchain* swapchain) override {
            const XrResult result = OpenXrApi::xrCreateSwapchain(session, createInfo, swapchain);
            if (XR_SUCCEEDED(result)) {
                std::lock_guard lock(m_mutex);
                const std::string desc = fmt::format("#{} {}x{} arraySize={} faces={} mips={} samples={} "
                                                     "format={} usage=0x{:x} createFlags=0x{:x}",
                                                     m_swapchains.size(),
                                                     createInfo->width,
                                                     createInfo->height,
                                                     createInfo->arraySize,
                                                     createInfo->faceCount,
                                                     createInfo->mipCount,
                                                     createInfo->sampleCount,
                                                     createInfo->format,
                                                     createInfo->usageFlags,
                                                     createInfo->createFlags);
                m_swapchains[*swapchain] = desc;
                Log(fmt::format("xrCreateSwapchain: {}\n", desc));
            }
            return result;
        }

        XrResult xrLocateViews(XrSession session,
                               const XrViewLocateInfo* viewLocateInfo,
                               XrViewState* viewState,
                               uint32_t viewCapacityInput,
                               uint32_t* viewCountOutput,
                               XrView* views) override {
            const XrResult result = OpenXrApi::xrLocateViews(
                session, viewLocateInfo, viewState, viewCapacityInput, viewCountOutput, views);
            if (XR_FAILED(result) || !views || viewCapacityInput == 0 || session != m_session) {
                return result;
            }

            std::lock_guard lock(m_mutex);

            // Step 2 correction: hand the app a reshaped FOV (OpenComposite submits it back unchanged).
            if (m_settings.fovMode != FovMode::Off &&
                viewLocateInfo->viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO &&
                *viewCountOutput >= 2) {
                const XrFovf rawL = views[0].fov, rawR = views[1].fov;
                ReshapeFov(m_settings.fovMode, views[0].fov, views[1].fov);
                if (!m_loggedReshape) {
                    m_loggedReshape = true;
                    Log(fmt::format("fov_mode={} reshapes the FOV given to the app:\n", FovModeName(m_settings.fovMode)));
                    Log(fmt::format("  LEFT  runtime: {}\n", Fmt(rawL)));
                    Log(fmt::format("  LEFT  given  : {}\n", Fmt(views[0].fov)));
                    Log(fmt::format("  RIGHT runtime: {}\n", Fmt(rawR)));
                    Log(fmt::format("  RIGHT given  : {}\n", Fmt(views[1].fov)));
                    auto area = [](const XrFovf& f) {
                        return (std::tan(f.angleRight) - std::tan(f.angleLeft)) *
                               (std::tan(f.angleUp) - std::tan(f.angleDown));
                    };
                    Log(fmt::format("  image-plane area vs runtime: LEFT x{:.3f}, RIGHT x{:.3f} (same resolution = that "
                                    "much lower pixel density; raise SteamVR render resolution to compensate)\n",
                                    area(views[0].fov) / area(rawL),
                                    area(views[1].fov) / area(rawR)));
                }
            }

            LocatedViews located;
            located.space = viewLocateInfo->space;
            located.time = viewLocateInfo->displayTime;
            for (uint32_t i = 0; i < std::min(*viewCountOutput, 2u); i++) {
                located.pose[i] = views[i].pose;
                located.fov[i] = views[i].fov;
            }
            located.count = std::min(*viewCountOutput, 2u);
            m_recentLocates.push_back(located);
            while (m_recentLocates.size() > 8) {
                m_recentLocates.pop_front();
            }

            // Log what the app is given: first few calls, then on the same cadence as frames.
            if (m_locateCallsLogged < m_settings.detailedFrames || shouldLogFrame(m_frameIndex)) {
                if (m_locateCallsLogged < m_settings.detailedFrames || m_lastLocateLoggedFrame != m_frameIndex) {
                    m_locateCallsLogged++;
                    m_lastLocateLoggedFrame = m_frameIndex;
                    const std::string prefix = fmt::format("[frame {}] xrLocateViews", m_frameIndex);
                    Log(fmt::format("{}: space={} viewConfig={} time={} stateFlags=0x{:x} views={}\n",
                                    prefix,
                                    spaceName(viewLocateInfo->space),
                                    xr::ToCString(viewLocateInfo->viewConfigurationType),
                                    viewLocateInfo->displayTime,
                                    viewState->viewStateFlags,
                                    *viewCountOutput));
                    for (uint32_t i = 0; i < *viewCountOutput; i++) {
                        Log(fmt::format("{}  {} given: {}\n", prefix, EyeName(i), Fmt(views[i].pose)));
                        Log(fmt::format("{}  {} given: {}\n", prefix, EyeName(i), Fmt(views[i].fov)));
                    }
                    if (*viewCountOutput >= 2) {
                        LogEyePair(prefix.c_str(), views[0].pose, views[1].pose, views[0].fov, views[1].fov);
                    }
                }
            }

            return result;
        }

        XrResult xrEndFrame(XrSession session, const XrFrameEndInfo* frameEndInfo) override {
            if (session == m_session && frameEndInfo && frameEndInfo->type == XR_TYPE_FRAME_END_INFO) {
                try {
                    analyzeFrame(session, frameEndInfo);
                } catch (std::exception& exc) {
                    ErrorLog(fmt::format("analyzeFrame: {}\n", exc.what()));
                }
                maybeReloadOffsets();

                // Step 2 correction: per-eye vertical offset applied only to what the compositor is told,
                // i.e. it moves where that eye's rendered image is displayed (+ = higher).
                const float offL = m_settings.leftVerticalOffsetDeg / kRadToDeg;
                const float offR = m_settings.rightVerticalOffsetDeg / kRadToDeg;
                if (offL != 0.f || offR != 0.f) {
                    std::vector<const XrCompositionLayerBaseHeader*> layers(frameEndInfo->layers,
                                                                            frameEndInfo->layers + frameEndInfo->layerCount);
                    std::deque<XrCompositionLayerProjection> projCopies;
                    std::deque<std::vector<XrCompositionLayerProjectionView>> viewCopies;
                    for (auto& layer : layers) {
                        if (!layer || layer->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
                            continue;
                        }
                        const auto* proj = reinterpret_cast<const XrCompositionLayerProjection*>(layer);
                        auto& views = viewCopies.emplace_back(proj->views, proj->views + proj->viewCount);
                        for (uint32_t i = 0; i < views.size() && i < 2; i++) {
                            const float off = i == 0 ? offL : offR;
                            views[i].fov.angleUp += off;
                            views[i].fov.angleDown += off;
                        }
                        auto& copy = projCopies.emplace_back(*proj);
                        copy.views = views.data();
                        layer = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&copy);
                    }
                    XrFrameEndInfo info = *frameEndInfo;
                    info.layers = layers.data();
                    return OpenXrApi::xrEndFrame(session, &info);
                }
            }
            return OpenXrApi::xrEndFrame(session, frameEndInfo);
        }

      private:
        struct LocatedViews {
            XrSpace space{XR_NULL_HANDLE};
            XrTime time{0};
            uint32_t count{0};
            XrPosef pose[2]{};
            XrFovf fov[2]{};
        };

        bool shouldLogFrame(uint64_t frame) const {
            return frame < m_settings.detailedFrames ||
                   (m_settings.logEveryNFrames && (frame % m_settings.logEveryNFrames) == 0);
        }

        std::string spaceName(XrSpace space) const {
            const auto it = m_spaces.find(space);
            return it != m_spaces.end() ? it->second : fmt::format("space@{}", (void*)space);
        }

        std::string swapchainName(XrSwapchain swapchain) const {
            const auto it = m_swapchains.find(swapchain);
            return it != m_swapchains.end() ? it->second : fmt::format("swapchain@{}", (void*)swapchain);
        }

        void analyzeFrame(XrSession session, const XrFrameEndInfo* frameEndInfo) {
            std::lock_guard lock(m_mutex);

            const uint64_t frame = m_frameIndex++;
            bool logThisFrame = shouldLogFrame(frame);
            std::vector<std::string> lines;

            const std::string prefix = fmt::format("[frame {}] xrEndFrame", frame);
            lines.push_back(fmt::format("{}: time={} blend={} layers={}\n",
                                        prefix,
                                        frameEndInfo->displayTime,
                                        xr::ToCString(frameEndInfo->environmentBlendMode),
                                        frameEndInfo->layerCount));

            // Runtime's view of the eyes relative to the head, at this frame's display time.
            XrView headViews[2]{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
            uint32_t headViewCount = 0;
            if (m_viewSpace != XR_NULL_HANDLE) {
                XrViewLocateInfo info{XR_TYPE_VIEW_LOCATE_INFO};
                info.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                info.displayTime = frameEndInfo->displayTime;
                info.space = m_viewSpace;
                XrViewState state{XR_TYPE_VIEW_STATE};
                if (XR_FAILED(OpenXrApi::xrLocateViews(session, &info, &state, 2, &headViewCount, headViews))) {
                    headViewCount = 0;
                }
            }
            // Compare against what the app should have received (runtime FOV after fov_mode). The RUNTIME lines
            // below therefore show the reshaped FOV when fov_mode != off; the raw one is logged once at startup.
            if (headViewCount == 2) {
                ReshapeFov(m_settings.fovMode, headViews[0].fov, headViews[1].fov);
            }
            if (headViewCount == 2 && logThisFrame) {
                for (uint32_t i = 0; i < 2; i++) {
                    lines.push_back(
                        fmt::format("{}  {} RUNTIME eye-in-head: {}\n", prefix, EyeName(i), Fmt(headViews[i].pose)));
                    lines.push_back(
                        fmt::format("{}  {} RUNTIME eye-in-head: {}\n", prefix, EyeName(i), Fmt(headViews[i].fov)));
                }
            }

            bool mismatch = false;
            for (uint32_t l = 0; l < frameEndInfo->layerCount; l++) {
                const XrCompositionLayerBaseHeader* base = frameEndInfo->layers[l];
                if (!base) {
                    continue;
                }
                const std::string layerSpace = spaceName(base->space);
                if (base->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
                    lines.push_back(fmt::format("{}  layer[{}]: {} space={} flags=0x{:x}\n",
                                                prefix,
                                                l,
                                                xr::ToCString(base->type),
                                                layerSpace,
                                                base->layerFlags));
                    continue;
                }

                const auto* proj = reinterpret_cast<const XrCompositionLayerProjection*>(base);
                lines.push_back(fmt::format("{}  layer[{}]: PROJECTION space={} flags=0x{:x} views={}\n",
                                            prefix,
                                            l,
                                            layerSpace,
                                            proj->layerFlags,
                                            proj->viewCount));

                // Head pose in the layer's space, to express submitted poses relative to the head.
                bool haveHead = false;
                XrPosef headInLayer{};
                if (m_viewSpace != XR_NULL_HANDLE) {
                    XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
                    if (XR_SUCCEEDED(OpenXrApi::xrLocateSpace(m_viewSpace, base->space, frameEndInfo->displayTime, &loc)) &&
                        (loc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) &&
                        (loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) {
                        headInLayer = loc.pose;
                        haveHead = true;
                    }
                }

                // What the app was given by its own xrLocateViews for this display time and space, if any.
                const LocatedViews* given = nullptr;
                for (auto it = m_recentLocates.rbegin(); it != m_recentLocates.rend(); ++it) {
                    if (it->time == frameEndInfo->displayTime && it->space == base->space) {
                        given = &*it;
                        break;
                    }
                }
                if (logThisFrame) {
                    lines.push_back(fmt::format("{}  matching app xrLocateViews for this time/space: {}\n",
                                                prefix,
                                                given ? "found" : "NOT found (app located with another time or space)"));
                }

                for (uint32_t i = 0; i < proj->viewCount; i++) {
                    const XrCompositionLayerProjectionView& v = proj->views[i];
                    if (logThisFrame) {
                        lines.push_back(fmt::format("{}  {} SUBMITTED (layer space): {}\n", prefix, EyeName(i), Fmt(v.pose)));
                        lines.push_back(fmt::format("{}  {} SUBMITTED: {}\n", prefix, EyeName(i), Fmt(v.fov)));
                        lines.push_back(fmt::format("{}  {} SUBMITTED image: {} rect=({}) arrayIndex={}\n",
                                                    prefix,
                                                    EyeName(i),
                                                    swapchainName(v.subImage.swapchain),
                                                    xr::ToString(v.subImage.imageRect),
                                                    v.subImage.imageArrayIndex));
                        for (auto* entry = reinterpret_cast<const XrBaseInStructure*>(v.next); entry;
                             entry = entry->next) {
                            lines.push_back(fmt::format(
                                "{}  {} SUBMITTED next-chain: {}\n", prefix, EyeName(i), xr::ToCString(entry->type)));
                        }
                    }

                    if (given && i < given->count) {
                        const float a = AngleBetween(given->pose[i].orientation, v.pose.orientation);
                        const float p = Length(Sub(given->pose[i].position, v.pose.position)) * 1000.f;
                        const float f = MaxFovDiffDeg(given->fov[i], v.fov);
                        if (logThisFrame) {
                            lines.push_back(fmt::format("{}  {} submitted-vs-given: rot {:.4f} deg, pos {:.3f} mm, "
                                                        "fov {:.4f} deg\n",
                                                        prefix,
                                                        EyeName(i),
                                                        a,
                                                        p,
                                                        f));
                        }
                    }

                    if (haveHead && i < headViewCount && i < 2) {
                        const XrPosef submittedInHead = Relative(headInLayer, v.pose);
                        const float a = AngleBetween(headViews[i].pose.orientation, submittedInHead.orientation);
                        const float p = Length(Sub(headViews[i].pose.position, submittedInHead.position)) * 1000.f;
                        const float f = MaxFovDiffDeg(headViews[i].fov, v.fov);
                        const XrPosef delta = Relative(headViews[i].pose, submittedInHead);
                        m_maxAngleMismatch[i] = std::max(m_maxAngleMismatch[i], a);
                        m_maxFovMismatch[i] = std::max(m_maxFovMismatch[i], f);
                        const bool bad = a > m_settings.mismatchThresholdDeg || f > m_settings.mismatchThresholdDeg;
                        mismatch = mismatch || bad;
                        if (logThisFrame || bad) {
                            lines.push_back(fmt::format(
                                "{}  {} SUBMITTED eye-in-head: {}\n", prefix, EyeName(i), Fmt(submittedInHead)));
                            lines.push_back(fmt::format("{}  {} submitted-vs-RUNTIME: rot {:.4f} deg, pos {:.3f} mm, "
                                                        "fov {:.4f} deg{} | delta: {}\n",
                                                        prefix,
                                                        EyeName(i),
                                                        a,
                                                        p,
                                                        f,
                                                        bad ? "  <-- MISMATCH" : "",
                                                        Fmt(delta)));
                        }
                    }
                }

                if (logThisFrame && proj->viewCount >= 2) {
                    LogEyePairToLines(lines, prefix + " SUBMITTED", proj->views[0], proj->views[1]);
                }
            }

            const bool periodic = logThisFrame;
            if (mismatch && !logThisFrame) {
                if (m_mismatchLogs >= m_settings.maxMismatchLogs) {
                    return;
                }
                if (++m_mismatchLogs == m_settings.maxMismatchLogs) {
                    lines.push_back(fmt::format("{}  (max_mismatch_logs reached, further mismatch-only frames are "
                                                "not logged; periodic frames still are)\n",
                                                prefix));
                }
                logThisFrame = true;
            }

            if (logThisFrame) {
                for (auto& line : lines) {
                    Log(line);
                }
            }
            if (periodic && headViewCount == 2) {
                const std::string p2 = prefix + " RUNTIME";
                LogEyePair(p2.c_str(), headViews[0].pose, headViews[1].pose, headViews[0].fov, headViews[1].fov);
            }
        }

        static void LogEyePairToLines(std::vector<std::string>& lines,
                                      const std::string& prefix,
                                      const XrCompositionLayerProjectionView& l,
                                      const XrCompositionLayerProjectionView& r) {
            const Euler el = ToEuler(l.pose.orientation), er = ToEuler(r.pose.orientation);
            lines.push_back(fmt::format("{}  eye-pair: IPD={:.2f}mm | angle between eyes={:.4f} deg | pitch(L-R)={:+.4f} "
                                        "roll(L-R)={:+.4f} | vCenter(L-R)={:+.4f} deg\n",
                                        prefix,
                                        Length(Sub(r.pose.position, l.pose.position)) * 1000.f,
                                        AngleBetween(l.pose.orientation, r.pose.orientation),
                                        el.pitch - er.pitch,
                                        el.roll - er.roll,
                                        ((l.fov.angleUp + l.fov.angleDown) - (r.fov.angleUp + r.fov.angleDown)) / 2.f *
                                            kRadToDeg));
        }

        std::filesystem::file_time_type iniWriteTime() const {
            std::error_code ec;
            const auto t = std::filesystem::last_write_time(m_iniPath, ec);
            return ec ? std::filesystem::file_time_type{} : t;
        }

        // Live tuning: the vertical offsets are re-read when settings.ini changes (checked ~once a second).
        // fov_mode is NOT reloaded: IL-2 may cache its projection at startup, so changing it needs a restart.
        void maybeReloadOffsets() {
            if (++m_reloadCounter % 90 != 0) {
                return;
            }
            const auto t = iniWriteTime();
            if (t == m_iniWriteTime) {
                return;
            }
            m_iniWriteTime = t;
            const Settings fresh = LoadSettings(m_iniPath);
            if (fresh.leftVerticalOffsetDeg != m_settings.leftVerticalOffsetDeg ||
                fresh.rightVerticalOffsetDeg != m_settings.rightVerticalOffsetDeg) {
                m_settings.leftVerticalOffsetDeg = fresh.leftVerticalOffsetDeg;
                m_settings.rightVerticalOffsetDeg = fresh.rightVerticalOffsetDeg;
                Log(fmt::format("[frame {}] settings.ini reloaded: left_vertical_offset_deg={:+.3f} "
                                "right_vertical_offset_deg={:+.3f}\n",
                                m_frameIndex,
                                m_settings.leftVerticalOffsetDeg,
                                m_settings.rightVerticalOffsetDeg));
            }
            if (fresh.fovMode != m_settings.fovMode) {
                Log(fmt::format("[frame {}] settings.ini: fov_mode changed to {} -- takes effect after restarting IL-2\n",
                                m_frameIndex,
                                FovModeName(fresh.fovMode)));
            }
        }

        bool m_bypassApiLayer{false};
        Settings m_settings;
        std::filesystem::path m_iniPath;
        std::filesystem::file_time_type m_iniWriteTime{};
        uint64_t m_reloadCounter{0};
        bool m_loggedReshape{false};
        XrSystemId m_systemId{XR_NULL_SYSTEM_ID};

        std::mutex m_mutex;
        XrSession m_session{XR_NULL_HANDLE};
        XrSpace m_viewSpace{XR_NULL_HANDLE};
        std::map<XrSpace, std::string> m_spaces;
        std::map<XrSwapchain, std::string> m_swapchains;
        std::deque<LocatedViews> m_recentLocates;
        uint64_t m_frameIndex{0};
        uint64_t m_lastLocateLoggedFrame{UINT64_MAX};
        uint32_t m_locateCallsLogged{0};
        uint32_t m_mismatchLogs{0};
        float m_maxAngleMismatch[2]{};
        float m_maxFovMismatch[2]{};
    };

    OpenXrApi* GetInstance() {
        if (!g_instance) {
            g_instance = std::make_unique<OpenXrLayer>();
        }
        return g_instance.get();
    }

} // namespace openxr_api_layer

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    switch (ul_reason_for_call) {
    case DLL_PROCESS_ATTACH:
        TraceLoggingRegister(openxr_api_layer::log::g_traceProvider);
        break;

    case DLL_PROCESS_DETACH:
        TraceLoggingUnregister(openxr_api_layer::log::g_traceProvider);
        break;

    case DLL_THREAD_ATTACH:
    case DLL_THREAD_DETACH:
        break;
    }
    return TRUE;
}
