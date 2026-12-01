#pragma once

#include "Core.h"
#include "SexLab/ISceneProvider.h"

namespace slsg
{
    // Shared by SexLab 1.66b and SexLab P+, which use the same SexLab.esm forms (checked in both
    // frameworks' sslThreadSlots.psc and sslSystemConfig.psc):
    //  - the 15 thread quests' ActorAlias* aliases say who is in each scene,
    //  - rank >= 1 on SexLabAnimatingFaction says the actor is still locked in it,
    //  - mod events (AnimationStart, SSL_CLEAR_Thread<N>, ...) say when to look again and when a scene ends.
    // Events can arrive late or out of order, so the cast is always read from the quests.
    class ThreadSceneProvider : public ISceneProvider, public RE::BSTEventSink<SKSE::ModCallbackEvent>
    {
    public:
        // Looks up the forms and registers for mod events. False if SexLab.esm's forms are missing.
        bool Init();

        bool Poll() override;
        void Reset() override;
        [[nodiscard]] bool ConsumeDirty() override { return _dirty.exchange(false); }
        [[nodiscard]] const std::vector<SceneInfo>& Scenes() const override { return _scenes; }
        [[nodiscard]] bool IsAnimating(RE::Actor* a_actor) const override;

        RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>* a_source) override;

    protected:
        // Maps a SexLabGenderFaction rank to a kind, or nothing to use the base sex.
        [[nodiscard]] virtual std::optional<ParticipantKind> KindFromGenderRank(std::int32_t a_rank) const = 0;

    private:
        [[nodiscard]] std::optional<SceneInfo> ReadThread(int a_index);
        [[nodiscard]] ParticipantKind Classify(RE::Actor* a_actor) const;

        std::atomic<bool> _dirty{ true };
        core::ThreadStages _stages;
        RE::TESFaction* _animatingFaction{ nullptr };
        RE::TESFaction* _genderFaction{ nullptr };
        std::vector<RE::TESQuest*> _threads;
        std::vector<SceneInfo> _scenes;
        std::uint32_t _childThreads{ 0 };  // threads already reported as including a child
    };
}
