#pragma once

namespace slsg::HeadTrack
{
    enum class GateKind : std::uint8_t
    {
        GraphBool,
        GraphInt,
        ActorStateBit  // ActorState::actorState2.headTracking
    };

    // Something forced while a gaze is held, and the value to put back afterwards.
    struct Gate
    {
        RE::BSFixedString name;  // resolved once on acquire; read and written every frame
        GateKind kind{ GateKind::GraphBool };
        std::int32_t prior{ 0 };
        std::int32_t desired{ 0 };
        bool isNPCGate{ false };
        bool written{ false };  // forced at least once
    };

    // Per-actor state of the engine look-at being driven.
    struct Hold
    {
        bool acquired{ false };
        bool allowSpine{ false };  // whether bHeadTrackSpine is left alone
        std::vector<Gate> gates;
    };

    enum class ReleaseMode
    {
        RestorePrior,  // put back what the framework or engine last set (actor still locked, or never managed)
        SceneExit,     // actor already left the scene: a framework-managed IsNPC goes to its natural value
        NoWrite        // actor or graph gone (unload, game load): just forget
    };

    struct ReleaseContext
    {
        bool frameworkManagesIsNPC{ false };
        std::int32_t playerNaturalIsNPC{ 0 };
    };

    // Opens the look-at gates and feeds the world-space point to AIProcess::SetHeadtrackTarget.
    // Called right after the engine's own Actor::ProcessTracking (and as a fallback from the frame hook)
    // every frame while the gaze is held, because SexLab P+ and the engine close the gates again.
    // A gate changed by someone else between writes becomes the new value to restore.
    // A change of a_allowSpine is applied to a gaze that's already held.
    bool Apply(RE::Actor* a_actor, const RE::NiPoint3& a_point, Hold& a_hold, bool a_allowSpine);

    // Restores the gates according to a_mode and lets vanilla head tracking pick a target at once.
    void Release(RE::Actor* a_actor, Hold& a_hold, ReleaseMode a_mode, const ReleaseContext& a_context);

    // "NPC Head [Head]", the skeleton's head bone.
    [[nodiscard]] const RE::BSFixedString& HeadBoneName();

    // World position of the active render camera (first person, third person and free camera).
    [[nodiscard]] std::optional<RE::NiPoint3> CameraPoint();

    // World position of an actor's head: process head node, then "NPC Head [Head]", then position + height.
    [[nodiscard]] std::optional<RE::NiPoint3> HeadPoint(RE::Actor* a_actor);

    // Current value of the IsNPC graph variable, if the graph has it.
    [[nodiscard]] std::optional<std::int32_t> ReadIsNPC(RE::Actor* a_actor);
}
