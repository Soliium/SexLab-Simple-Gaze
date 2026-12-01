#pragma once

#include "Core.h"

namespace slsg::EyeTrack
{
    struct Entry
    {
        const RE::BSFaceGenAnimationData* face{ nullptr };
        core::EyeAngles angles;
    };

    // Detours BSFaceGenAnimationData::KeyframesUpdate (Address Library ID 25983 SE / 26598 AE) with MinHook.
    // The engine works the eye angles out again from its own head tracking on every face update, so ours
    // are written right after it. Call from SKSEPluginLoad.
    bool Install();

    [[nodiscard]] bool Installed();

    // Replaces the set of faces whose eyes are driven (main thread, once per frame). The detour only copies
    // these numbers onto the face being updated, whichever thread updates faces.
    void Publish(std::vector<Entry>&& a_entries);

    // Head-relative eye angles for a_actor to look at a world point, clamped to the engine's range.
    [[nodiscard]] std::optional<core::EyeAngles> Compute(RE::Actor* a_actor, const RE::NiPoint3& a_point, bool a_invertHeading, bool a_invertPitch);

    // Where to aim at another actor's eyes: eye bone, then head point.
    [[nodiscard]] std::optional<RE::NiPoint3> EyePoint(RE::Actor* a_actor);
}
