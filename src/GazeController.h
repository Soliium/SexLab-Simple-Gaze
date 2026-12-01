#pragma once

#include "HeadTrack.h"
#include "SexLab/ISceneProvider.h"

namespace slsg
{
    struct Settings;

    enum class GazeMode : std::uint8_t
    {
        Off,
        Camera,
        Actor
    };

    // What a key asks for. Bits, so the input handler can queue them for the next frame.
    enum class Action : std::uint32_t
    {
        CycleActor = 1,
        CycleHead = 2,
        CycleEyes = 4
    };

    // Owns the selection and each actor's gaze (a head channel and an eye channel, independent of each other).
    //  - Update, the queued key actions and the SKSE message handlers run on the main thread.
    //  - OnProcessTracking runs from the actors' ProcessTracking hook, wherever the engine calls it; away from
    //    the main thread it only try-locks, so it can never block the game.
    class GazeController
    {
    public:
        static GazeController& Get();

        // From the key handler; carried out on the next frame.
        void Request(Action a_action);

        // Once per frame from the main-thread frame hook: key actions, scene checks, cleanup, eyes,
        // and a fallback head feed.
        void Update();

        // Right after the engine's Actor::ProcessTracking: applies the head gaze last, so neither the engine
        // nor other head-tracking plugins (e.g. TDM) override it before the graph update.
        void OnProcessTracking(RE::Actor* a_actor);

        // Forgets every gaze without touching the old world, for a game load.
        void OnGameLoad();

    private:
        struct Channel
        {
            GazeMode mode{ GazeMode::Off };
            RE::ActorHandle target;
            RE::FormID targetID{ 0 };

            [[nodiscard]] bool Active() const { return mode != GazeMode::Off; }
        };

        struct GazeState
        {
            RE::ActorHandle actor;
            RE::FormID actorID{ 0 };
            Channel head;
            Channel eyes;
            HeadTrack::Hold hold;
            std::uint64_t lastHookFrame{ 0 };

            [[nodiscard]] bool Active() const { return head.Active() || eyes.Active(); }
        };

        struct EyeRelease
        {
            RE::ActorHandle actor;
            std::uint32_t framesLeft{ 0 };
        };

        // Actor -> thread, for scenes still playing and for scenes P+ has started to end.
        struct Membership
        {
            std::unordered_map<RE::FormID, int> playing;
            std::unordered_map<RE::FormID, int> finishing;
        };

        GazeController() = default;

        [[nodiscard]] const SceneInfo* FindCurrentScene(const Settings& a_settings) const;
        [[nodiscard]] static std::vector<RE::Actor*> SceneActors(const SceneInfo& a_scene);
        [[nodiscard]] static Membership BuildMembership();
        [[nodiscard]] static std::optional<RE::NiPoint3> TargetPoint(const Channel& a_channel, bool a_forEyes);
        [[nodiscard]] std::string DescribeGaze(RE::FormID a_actorID) const;
        [[nodiscard]] HeadTrack::ReleaseContext ReleaseContext() const;

        void RunActions(std::uint32_t a_actions, const Settings& a_settings);
        void CycleActor(const Settings& a_settings);
        void CycleChannel(const Settings& a_settings, bool a_eyes);
        void Validate();
        bool ApplyHead(GazeState& a_state, RE::Actor* a_actor);
        void PublishEyes(const Settings& a_settings);
        void ReleaseHead(GazeState& a_state, HeadTrack::ReleaseMode a_mode, std::string_view a_reason);
        void ReleaseEyes(GazeState& a_state, bool a_noWrite, std::string_view a_reason);
        void ReleaseState(GazeState& a_state, HeadTrack::ReleaseMode a_mode, std::string_view a_reason);
        void ClearAll(std::string_view a_reason, bool a_noWrite);
        void PublishCounts();

        mutable std::recursive_mutex _lock;  // guards everything below up to the atomics
        std::unordered_map<RE::FormID, GazeState> _states;
        std::vector<EyeRelease> _eyeReleases;
        bool _eyesPublished{ false };  // EyeTrack's table isn't empty
        RE::FormID _selected{ 0 };
        RE::TESObjectCELL* _lastCell{ nullptr };  // only compared, never dereferenced
        bool _wasEnabled{ true };
        std::int32_t _playerNaturalIsNPC{ 0 };
        std::chrono::steady_clock::time_point _nextPoll{};

        std::atomic<std::uint32_t> _requests{ 0 };
        // Lock-free fast path for the ProcessTracking hook (called for every high-process actor each frame).
        std::atomic<std::size_t> _activeHeads{ 0 };
        // Disabled and fully cleaned up (gazes released, eyes handed back): Update returns at once.
        std::atomic<bool> _idle{ false };
        std::atomic<bool> _allowSpine{ false };
        std::atomic<std::uint64_t> _frame{ 0 };
    };
}
