#include "HeadTrack.h"

namespace slsg::HeadTrack
{
    namespace
    {
        constexpr auto IsNPCName = "IsNPC"sv;
        constexpr auto HeadTrackingName = "bHeadTracking"sv;
        constexpr auto HeadTrackSpineName = "bHeadTrackSpine"sv;
        constexpr auto ActorStateBitName = "actorState2.headTracking"sv;
        // Present only on graphs patched by True Directional Movement. TDM then owns the player's IsNPC
        // (it intercepts every write and forces 0) and gates the look-at with actorState2.headTracking.
        constexpr auto TDMPatchMarker = "tdmHeadtrackingSKSE"sv;

        std::optional<std::int32_t> Read(RE::Actor* a_actor, const Gate& a_gate)
        {
            switch (a_gate.kind) {
            case GateKind::GraphInt:
                {
                    std::int32_t value = 0;
                    if (a_actor->GetGraphVariableInt(a_gate.name, value)) {
                        return value;
                    }
                    return std::nullopt;
                }
            case GateKind::GraphBool:
                {
                    bool value = false;
                    if (a_actor->GetGraphVariableBool(a_gate.name, value)) {
                        return value ? 1 : 0;
                    }
                    return std::nullopt;
                }
            case GateKind::ActorStateBit:
                if (const auto* state = a_actor->AsActorState()) {
                    return state->actorState2.headTracking ? 1 : 0;
                }
                return std::nullopt;
            }
            return std::nullopt;
        }

        void Write(RE::Actor* a_actor, const Gate& a_gate, std::int32_t a_value)
        {
            switch (a_gate.kind) {
            case GateKind::GraphInt:
                a_actor->SetGraphVariableInt(a_gate.name, a_value);
                break;
            case GateKind::GraphBool:
                a_actor->SetGraphVariableBool(a_gate.name, a_value != 0);
                break;
            case GateKind::ActorStateBit:
                if (auto* state = a_actor->AsActorState()) {
                    state->actorState2.headTracking = a_value != 0 ? 1u : 0u;
                }
                break;
            }
        }

        void AddGate(RE::Actor* a_actor, Hold& a_hold, std::string_view a_name, GateKind a_kind, std::int32_t a_desired, bool a_isNPCGate = false)
        {
            Gate gate{ RE::BSFixedString{ a_name }, a_kind, 0, a_desired, a_isNPCGate, false };
            if (const auto current = Read(a_actor, gate)) {
                gate.prior = *current;
                a_hold.gates.push_back(std::move(gate));
            }
        }

        bool IsSpineGate(const Gate& a_gate)
        {
            return std::string_view(a_gate.name.c_str()) == HeadTrackSpineName;
        }

        void Acquire(RE::Actor* a_actor, Hold& a_hold, bool a_allowSpine)
        {
            a_hold.gates.clear();

            AddGate(a_actor, a_hold, ActorStateBitName, GateKind::ActorStateBit, 1);

            bool tdmPatched = false;
            if (!a_actor->GetGraphVariableBool(RE::BSFixedString{ TDMPatchMarker }, tdmPatched)) {
                // Vanilla binding of the look-at modifier. SexLab P+ reads and writes it as an int; fall back to bool.
                std::int32_t isNPC = 0;
                if (a_actor->GetGraphVariableInt(RE::BSFixedString{ IsNPCName }, isNPC)) {
                    AddGate(a_actor, a_hold, IsNPCName, GateKind::GraphInt, 1, true);
                } else {
                    AddGate(a_actor, a_hold, IsNPCName, GateKind::GraphBool, 1, true);
                }
            }

            AddGate(a_actor, a_hold, HeadTrackingName, GateKind::GraphBool, 1);
            if (!a_allowSpine) {
                AddGate(a_actor, a_hold, HeadTrackSpineName, GateKind::GraphBool, 0);
            }

            a_hold.acquired = true;
            a_hold.allowSpine = a_allowSpine;

            if (spdlog::should_log(spdlog::level::debug)) {
                std::string summary;
                for (const auto& gate : a_hold.gates) {
                    summary += std::format("{}{}={}->{}", summary.empty() ? "" : ", ", gate.name.c_str(), gate.prior, gate.desired);
                }
                logger::debug("Head: tracking acquired on {:08X}{}: {}", a_actor->GetFormID(),
                    tdmPatched ? " (TDM behaviour patch)" : "", summary.empty() ? "no gates found" : summary);
            }
        }

        // The spine setting changed while the gaze is held: give bHeadTrackSpine back, or start holding it.
        void ChangeSpine(RE::Actor* a_actor, Hold& a_hold, bool a_allowSpine)
        {
            if (a_allowSpine) {
                const auto it = std::ranges::find_if(a_hold.gates, IsSpineGate);
                if (it != a_hold.gates.end()) {
                    if (const auto current = Read(a_actor, *it); !current || *current != it->prior) {
                        Write(a_actor, *it, it->prior);
                    }
                    a_hold.gates.erase(it);
                }
            } else if (std::ranges::none_of(a_hold.gates, IsSpineGate)) {
                AddGate(a_actor, a_hold, HeadTrackSpineName, GateKind::GraphBool, 0);
            }
            a_hold.allowSpine = a_allowSpine;
            logger::debug("Head: spine tracking {} on {:08X}", a_allowSpine ? "allowed" : "held", a_actor->GetFormID());
        }
    }

    bool Apply(RE::Actor* a_actor, const RE::NiPoint3& a_point, Hold& a_hold, bool a_allowSpine)
    {
        if (!a_actor || !a_actor->Is3DLoaded()) {
            return false;
        }
        auto* process = a_actor->GetActorRuntimeData().currentProcess;
        if (!process || !process->high) {
            return false;  // head tracking only runs for high-process actors
        }

        if (!a_hold.acquired) {
            Acquire(a_actor, a_hold, a_allowSpine);
        } else if (a_hold.allowSpine != a_allowSpine) {
            ChangeSpine(a_actor, a_hold, a_allowSpine);
        }

        for (auto& gate : a_hold.gates) {
            const auto current = Read(a_actor, gate);
            if (current && *current == gate.desired) {
                continue;
            }
            if (current && gate.written) {
                // Changed by someone else since the last write (e.g. SexLab P+ locking the actor again):
                // that is now the value to give back on release.
                gate.prior = *current;
            }
            Write(a_actor, gate, gate.desired);
            gate.written = true;
        }

        RE::NiPoint3 point = a_point;
        process->SetHeadtrackTarget(a_actor, point);
        return true;
    }

    void Release(RE::Actor* a_actor, Hold& a_hold, ReleaseMode a_mode, const ReleaseContext& a_context)
    {
        if (a_hold.acquired && a_mode != ReleaseMode::NoWrite && a_actor && a_actor->Is3DLoaded()) {
            const bool isPlayer = a_actor->IsPlayerRef();
            for (auto it = a_hold.gates.rbegin(); it != a_hold.gates.rend(); ++it) {
                std::int32_t value = it->prior;
                if (a_mode == ReleaseMode::SceneExit && it->isNPCGate && a_context.frameworkManagesIsNPC) {
                    // The framework restores its own saved value on unlock, possibly between our writes;
                    // use the value an unlocked actor naturally has instead of the in-scene 0.
                    value = isPlayer ? a_context.playerNaturalIsNPC : 1;
                }
                if (const auto current = Read(a_actor, *it); !current || *current != value) {
                    Write(a_actor, *it, value);
                }
            }

            // Vanilla picks its own target again when this timer runs out; zero it so it takes over at once.
            if (auto* process = a_actor->GetActorRuntimeData().currentProcess; process && process->high) {
                process->high->headTrackTargetTimer = 0.0f;
            }

            logger::debug("Head: tracking released on {:08X} ({})", a_actor->GetFormID(),
                a_mode == ReleaseMode::SceneExit ? "scene exit" : "restore");
        }

        a_hold = {};
    }

    const RE::BSFixedString& HeadBoneName()
    {
        static const RE::BSFixedString name{ "NPC Head [Head]" };
        return name;
    }

    std::optional<RE::NiPoint3> CameraPoint()
    {
        if (const auto* camera = RE::Main::WorldRootCamera()) {
            return camera->world.translate;
        }
        if (const auto* playerCamera = RE::PlayerCamera::GetSingleton(); playerCamera && playerCamera->cameraRoot) {
            return playerCamera->cameraRoot->world.translate;
        }
        return std::nullopt;
    }

    std::optional<RE::NiPoint3> HeadPoint(RE::Actor* a_actor)
    {
        if (!a_actor || !a_actor->Is3DLoaded()) {
            return std::nullopt;
        }

        // 1. The head node the AI process tracks (not for the player: it can be the first-person skeleton).
        if (!a_actor->IsPlayerRef()) {
            if (const auto* process = a_actor->GetActorRuntimeData().currentProcess; process && process->middleHigh) {
                if (const auto* head = process->middleHigh->headNode) {
                    return head->world.translate;
                }
            }
        }

        // 2. The skeleton's head bone on the third-person model.
        if (auto* root = a_actor->Get3D2()) {
            if (const auto* head = root->GetObjectByName(HeadBoneName())) {
                return head->world.translate;
            }
        }

        // 3. Reference position plus most of its height.
        auto position = a_actor->GetPosition();
        const auto height = a_actor->GetHeight();
        position.z += height > 1.0f ? height * 0.9f : 110.0f;
        return position;
    }

    std::optional<std::int32_t> ReadIsNPC(RE::Actor* a_actor)
    {
        if (!a_actor || !a_actor->Is3DLoaded()) {
            return std::nullopt;
        }
        std::int32_t value = 0;
        if (a_actor->GetGraphVariableInt(RE::BSFixedString{ IsNPCName }, value)) {
            return value;
        }
        bool flag = false;
        if (a_actor->GetGraphVariableBool(RE::BSFixedString{ IsNPCName }, flag)) {
            return flag ? 1 : 0;
        }
        return std::nullopt;
    }
}
