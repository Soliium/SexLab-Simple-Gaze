#include "EyeTrack.h"

#include "HeadTrack.h"

#include <MinHook.h>

namespace slsg::EyeTrack
{
    namespace
    {
        // Member function (float, bool) -> bool as a free function with an explicit this.
        using KeyframesUpdate = bool(RE::BSFaceGenAnimationData*, float, bool);
        KeyframesUpdate* g_original = nullptr;
        bool g_installed = false;

        using Table = std::vector<Entry>;
        // Replaced as a whole once per frame, so the detour reads it without a lock.
        std::atomic<std::shared_ptr<const Table>> g_table;
        std::atomic<bool> g_active{ false };

        bool KeyframesUpdateHook(RE::BSFaceGenAnimationData* a_this, float a_timeDelta, bool a_flag)
        {
            const bool result = g_original(a_this, a_timeDelta, a_flag);

            if (a_this && g_active.load(std::memory_order_acquire)) {
                const auto table = g_table.load();
                if (!table) {
                    return result;
                }
                const auto it = std::ranges::find(*table, a_this, &Entry::face);
                if (it != table->end()) {
                    // heading = base + offset is what the eye bones and Look morphs are built from; zero the offset
                    // so the engine's random eye wander doesn't drift off the target.
                    a_this->eyesHeadingBase = it->angles.heading;
                    a_this->eyesPitchBase = it->angles.pitch;
                    a_this->eyesHeadingOffset = 0.0f;
                    a_this->eyesPitchOffset = 0.0f;
                    a_this->eyesHeading = it->angles.heading;
                    a_this->eyesPitch = it->angles.pitch;
                }
            }
            return result;
        }

        RE::NiAVObject* FindNode(RE::Actor* a_actor, const RE::BSFixedString& a_name)
        {
            auto* root = a_actor ? a_actor->Get3D2() : nullptr;
            return root ? root->GetObjectByName(a_name) : nullptr;
        }

        const RE::BSFixedString& EyeBone()
        {
            static const RE::BSFixedString name{ "NPCEyeBone" };
            return name;
        }
    }

    bool Install()
    {
        if (g_installed) {
            return true;
        }
        if (const auto status = MH_Initialize(); status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
            logger::error("Eyes: MinHook didn't initialise ({})", MH_StatusToString(status));
            return false;
        }

        const REL::Relocation<std::uintptr_t> target{ RELOCATION_ID(25983, 26598) };
        void* trampoline = nullptr;
        if (const auto status = MH_CreateHook(reinterpret_cast<void*>(target.address()), reinterpret_cast<void*>(&KeyframesUpdateHook), &trampoline);
            status != MH_OK) {
            logger::error("Eyes: couldn't hook BSFaceGenAnimationData::KeyframesUpdate ({})", MH_StatusToString(status));
            return false;
        }
        g_original = reinterpret_cast<KeyframesUpdate*>(trampoline);
        if (const auto status = MH_EnableHook(reinterpret_cast<void*>(target.address())); status != MH_OK) {
            logger::error("Eyes: couldn't enable the detour ({})", MH_StatusToString(status));
            return false;
        }

        g_installed = true;
        logger::info("Eyes: hooked BSFaceGenAnimationData::KeyframesUpdate");
        return true;
    }

    bool Installed()
    {
        return g_installed;
    }

    void Publish(std::vector<Entry>&& a_entries)
    {
        std::erase_if(a_entries, [](const Entry& a_entry) { return a_entry.face == nullptr; });
        const bool active = !a_entries.empty();
        g_table.store(active ? std::make_shared<const Table>(std::move(a_entries)) : nullptr);
        g_active.store(active, std::memory_order_release);
    }

    std::optional<core::EyeAngles> Compute(RE::Actor* a_actor, const RE::NiPoint3& a_point, bool a_invertHeading, bool a_invertPitch)
    {
        const auto* head = FindNode(a_actor, HeadTrack::HeadBoneName());
        if (!head) {
            return std::nullopt;
        }
        const auto* eye = FindNode(a_actor, EyeBone());
        const auto origin = eye ? eye->world.translate : head->world.translate;
        const auto delta = a_point - origin;

        // Head bone space (same convention as the actor root): column 0 = right, 1 = forward, 2 = up.
        const auto& r = head->world.rotate.entry;
        const float right = r[0][0] * delta.x + r[1][0] * delta.y + r[2][0] * delta.z;
        const float forward = r[0][1] * delta.x + r[1][1] * delta.y + r[2][1] * delta.z;
        const float up = r[0][2] * delta.x + r[1][2] * delta.y + r[2][2] * delta.z;
        return core::EyeAnglesFor(right, forward, up, a_invertHeading, a_invertPitch);
    }

    std::optional<RE::NiPoint3> EyePoint(RE::Actor* a_actor)
    {
        if (!a_actor || !a_actor->Is3DLoaded()) {
            return std::nullopt;
        }
        if (const auto* eye = FindNode(a_actor, EyeBone())) {
            return eye->world.translate;
        }
        return HeadTrack::HeadPoint(a_actor);
    }
}
