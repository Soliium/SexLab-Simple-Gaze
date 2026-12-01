#include "Pulse.h"

#include "Core.h"

namespace slsg::Pulse
{
    namespace
    {
        constexpr float Duration = 0.3f;  // seconds
        constexpr float PeakAlpha = 0.7f;  // strength of the white at the middle of the pulse

        // The tint is an effect-shader fill on every part of the body, the same thing NiAVObject::TintScenegraph
        // sets. It's only put on parts with no effect already, so magic effects aren't touched.
        //
        // data is allocated here; holding a reference until every part has let go of it means the last
        // release (and the delete) always happens in this DLL, never in the game.
        struct State
        {
            RE::NiPointer<RE::NiAVObject> root;
            RE::BSTSmartPointer<RE::BSEffectShaderData> data;
            std::vector<RE::NiPointer<RE::BSShaderProperty>> parts;
            std::chrono::steady_clock::time_point start;
            RE::FormID actorID{ 0 };
        };

        State g_state;

        void SetStrength(float a_strength)
        {
            g_state.data->fillColor = RE::NiColorA{ 1.0f, 1.0f, 1.0f, a_strength * PeakAlpha };
            // Re-set on each part so the renderer picks up the new colour.
            for (const auto& part : g_state.parts) {
                if (part->effectData.get() == g_state.data.get()) {
                    part->SetEffectShaderData(g_state.data);
                }
            }
        }
    }

    void Start(RE::Actor* a_actor)
    {
        Stop();
        if (!a_actor || !a_actor->Is3DLoaded()) {
            return;
        }
        auto* root = a_actor->Get3D(false);
        auto* graphics = RE::BSGraphics::State::GetSingleton();
        if (!root || !graphics) {
            return;
        }

        RE::BSTSmartPointer<RE::BSEffectShaderData> data(new RE::BSEffectShaderData());
        data->baseTexture = graphics->GetRuntimeData().defaultTextureWhite;
        data->fillColor = RE::NiColorA{ 1.0f, 1.0f, 1.0f, 0.0f };

        std::vector<RE::NiPointer<RE::BSShaderProperty>> parts;
        RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geometry) -> RE::BSVisit::BSVisitControl {
            auto* property = a_geometry->GetGeometryRuntimeData().shaderProperty.get();
            if (property && property->AcceptsEffectData() && !property->effectData) {
                property->SetEffectShaderData(data);
                parts.emplace_back(property);
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        if (parts.empty()) {
            logger::debug("Pulse: {:08X} has no parts that take a tint", a_actor->GetFormID());
            return;
        }

        g_state.root = RE::NiPointer<RE::NiAVObject>(root);
        g_state.data = std::move(data);
        g_state.parts = std::move(parts);
        g_state.start = std::chrono::steady_clock::now();
        g_state.actorID = a_actor->GetFormID();
        logger::debug("Pulse: started on {:08X} ({} parts)", g_state.actorID, g_state.parts.size());
    }

    void Update()
    {
        if (!g_state.data) {
            return;
        }
        const auto elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - g_state.start).count();
        if (elapsed >= Duration) {
            Stop();
            return;
        }
        SetStrength(core::PulseIntensity(elapsed, Duration));
    }

    void Stop()
    {
        if (!g_state.data) {
            return;
        }
        // Only parts still showing this tint; anything another effect put there since stays.
        const RE::BSTSmartPointer<RE::BSEffectShaderData> none;
        for (const auto& part : g_state.parts) {
            if (part->effectData.get() == g_state.data.get()) {
                part->SetEffectShaderData(none);
            }
        }
        logger::debug("Pulse: ended on {:08X}", g_state.actorID);
        // Parts and model first, so the tint's last reference is the one released here.
        g_state.parts.clear();
        g_state.root.reset();
        g_state.data.reset();
        g_state.actorID = 0;
    }
}
