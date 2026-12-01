#pragma once

namespace slsg
{
    enum class ParticipantKind
    {
        Male,
        Female,
        Futa,  // SexLab P+ sex override only
        Creature
    };

    struct Participant
    {
        RE::ActorHandle handle;
        ParticipantKind kind{ ParticipantKind::Male };

        bool operator==(const Participant&) const = default;
    };

    // One running SexLab thread and its actors, in SexLab's position order.
    struct SceneInfo
    {
        int thread{ -1 };
        bool involvesPlayer{ false };
        // SexLab P+ announced the end (SSL_CLEAR_Thread<N>); the actors are about to be unlocked.
        bool finishing{ false };
        std::vector<Participant> participants;

        bool operator==(const SceneInfo&) const = default;
    };

    // Every SexLab scene in the game. One implementation per framework, picked at kDataLoaded.
    // Everything except event handling runs on the main thread.
    class ISceneProvider
    {
    public:
        virtual ~ISceneProvider() = default;

        // "SexLab", "SexLab P+" or "none".
        [[nodiscard]] virtual std::string_view Name() const = 0;

        // Re-reads every thread. Returns true when a scene started, ended or changed its cast.
        virtual bool Poll() = 0;

        // Forgets everything, for a game load.
        virtual void Reset() = 0;

        // True once after a SexLab event arrived, as a hint to poll now.
        [[nodiscard]] virtual bool ConsumeDirty() = 0;

        // The scenes found by the last Poll().
        [[nodiscard]] virtual const std::vector<SceneInfo>& Scenes() const = 0;

        // In a scene right now, from SexLab's animating faction.
        [[nodiscard]] virtual bool IsAnimating(RE::Actor* a_actor) const = 0;

        // The framework sets the IsNPC graph variable to 0 on locked actors and restores it on unlock (SexLab P+).
        [[nodiscard]] virtual bool ManagesIsNPC() const = 0;
    };

    namespace Scene
    {
        // Picks the provider for what's installed and logs the choice. Call once on kDataLoaded.
        void Initialize();

        // The active provider. A no-op provider before Initialize or when SexLab isn't installed.
        [[nodiscard]] ISceneProvider& Get();
    }
}
