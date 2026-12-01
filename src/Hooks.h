#pragma once

namespace slsg::Hooks
{
    // Per-frame main-thread hook (a call inside Main::Update). Call from SKSEPluginLoad, which runs on the main thread.
    void InstallFrameHook();

    // Character and PlayerCharacter ProcessTracking hooks. Call on kPostLoad, after every other plugin's
    // SKSEPluginLoad, so these wrap theirs (e.g. TDM's) and the gaze is the last look-at point written each frame.
    void InstallTrackingHooks();

    [[nodiscard]] bool IsMainThread();
}
