#include "SexLab/ThreadSceneProvider.h"

namespace slsg
{
    namespace
    {
        constexpr auto SexLabPlugin = "SexLab.esm"sv;

        // sslSystemConfig.psc: SexLabAnimatingFaction and SexLabGenderFaction.
        constexpr RE::FormID AnimatingFactionID = 0xE50F;
        constexpr RE::FormID GenderFactionID = 0x43A43;

        // sslThreadSlots.psc InstallSlots(), identical in SexLab 1.66b and P+ 2.19.0.
        constexpr std::array<RE::FormID, 15> ThreadQuestIDs{
            0x61EEF, 0x62452, 0x6C62C, 0x6C62D, 0x6C62E, 0x6C62F, 0x6C630, 0x6C631,
            0x6C632, 0x6C633, 0x6C634, 0x6C635, 0x6C636, 0x6C637, 0x6C638
        };

        // The thread quests name their actor slots ActorAlias000 and up. They also hold CenterAlias,
        // which can be an actor who isn't taking part.
        constexpr auto ActorAliasPrefix = "ActorAlias"sv;

        // P+ only: sent as a thread enters its Ending state, before any actor unlocks.
        constexpr auto ClearEventPrefix = "SSL_CLEAR_Thread"sv;

        // Sent by sslThreadModel through SendModEvent(name, thread_id) in both frameworks.
        constexpr std::array ThreadEvents{
            "AnimationStarting"sv, "AnimationStart"sv, "StageStart"sv, "AnimationChange"sv, "PositionChange"sv,
            "ActorsRelocated"sv, "ActorChangeStart"sv, "ActorChangeEnd"sv, "AnimationEnding"sv, "AnimationEnd"sv
        };

        std::string_view KindName(ParticipantKind a_kind)
        {
            switch (a_kind) {
            case ParticipantKind::Male:
                return "M"sv;
            case ParticipantKind::Female:
                return "F"sv;
            case ParticipantKind::Futa:
                return "Futa"sv;
            default:
                return "Creature"sv;
            }
        }

        std::string Describe(const SceneInfo& a_scene)
        {
            std::string text;
            for (const auto& participant : a_scene.participants) {
                const auto actor = participant.handle.get();
                if (!text.empty()) {
                    text += ", ";
                }
                text += std::format("{}({})", actor ? actor->GetDisplayFullName() : "<unloaded>", KindName(participant.kind));
            }
            return text;
        }

        const SceneInfo* FindThread(const std::vector<SceneInfo>& a_scenes, int a_thread)
        {
            const auto it = std::ranges::find(a_scenes, a_thread, &SceneInfo::thread);
            return it != a_scenes.end() ? &*it : nullptr;
        }
    }

    bool ThreadSceneProvider::Init()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) {
            return false;
        }

        _animatingFaction = data->LookupForm<RE::TESFaction>(AnimatingFactionID, SexLabPlugin);
        _genderFaction = data->LookupForm<RE::TESFaction>(GenderFactionID, SexLabPlugin);
        _threads.clear();
        for (const auto id : ThreadQuestIDs) {
            if (auto* quest = data->LookupForm<RE::TESQuest>(id, SexLabPlugin)) {
                _threads.push_back(quest);
            }
        }
        if (!_animatingFaction || _threads.size() != ThreadQuestIDs.size()) {
            logger::error("Scene: SexLab.esm forms not found (animating faction={}, threads={}/{})", _animatingFaction != nullptr,
                _threads.size(), ThreadQuestIDs.size());
            _threads.clear();
            return false;
        }
        if (!_genderFaction) {
            logger::warn("Scene: SexLabGenderFaction not found, sex comes from the actor base only");
        }

        if (auto* source = SKSE::GetModCallbackEventSource()) {
            source->AddEventSink(this);
        } else {
            logger::warn("Scene: no mod callback source, relying on polling alone");
        }
        logger::info("Scene: watching {} SexLab threads", _threads.size());
        return true;
    }

    RE::BSEventNotifyControl ThreadSceneProvider::ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*)
    {
        // Runs on a Papyrus thread, so this only sets flags and logs.
        if (!a_event || !a_event->sender || !a_event->sender->Is(RE::FormType::Quest)) {
            return RE::BSEventNotifyControl::kContinue;
        }
        const std::string_view name(a_event->eventName.c_str());
        constexpr auto threadCount = static_cast<int>(ThreadQuestIDs.size());

        // The thread number is in this event's name, not its argument.
        if (name.starts_with(ClearEventPrefix)) {
            if (const auto thread = core::ParseThreadIndex(name.substr(ClearEventPrefix.size()), threadCount)) {
                logger::debug("Scene: event {}", name);
                _stages.OnFinishing(*thread);
                _dirty.store(true);
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        if (std::ranges::find(ThreadEvents, name) != ThreadEvents.end()) {
            logger::debug("Scene: event {} thread={}", name, a_event->strArg.c_str());
            if (name == "AnimationStarting"sv) {
                if (const auto thread = core::ParseThreadIndex(a_event->strArg.c_str(), threadCount)) {
                    _stages.OnSetup(*thread);
                }
            }
            _dirty.store(true);
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    bool ThreadSceneProvider::IsAnimating(RE::Actor* a_actor) const
    {
        return a_actor && _animatingFaction && core::IsAnimatingRank(a_actor->GetFactionRank(_animatingFaction, a_actor->IsPlayerRef()));
    }

    ParticipantKind ThreadSceneProvider::Classify(RE::Actor* a_actor) const
    {
        if (!a_actor->HasKeywordString("ActorTypeNPC"sv)) {
            return ParticipantKind::Creature;
        }
        // sslActorLibrary.psc: the gender faction overrides the base sex when present.
        if (_genderFaction) {
            if (const auto kind = KindFromGenderRank(a_actor->GetFactionRank(_genderFaction, a_actor->IsPlayerRef()))) {
                return *kind;
            }
        }
        const auto* base = a_actor->GetActorBase();
        return base && base->GetSex() == RE::SEX::kFemale ? ParticipantKind::Female : ParticipantKind::Male;
    }

    std::optional<SceneInfo> ThreadSceneProvider::ReadThread(int a_index)
    {
        const auto* quest = _threads[static_cast<std::size_t>(a_index)];
        const auto playerHandle = RE::PlayerCharacter::GetSingleton()->GetHandle();

        std::vector<std::pair<std::uint32_t, RE::ActorHandle>> slots;
        for (const auto* alias : quest->aliases) {
            if (!alias || !std::string_view(alias->aliasName.c_str()).starts_with(ActorAliasPrefix)) {
                continue;
            }
            const auto ref = quest->GetAliasedRef(alias->aliasID).get();
            auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
            if (IsAnimating(actor)) {
                slots.emplace_back(alias->aliasID, actor->GetHandle());
            }
        }
        if (slots.empty()) {
            return std::nullopt;
        }

        // Alias IDs give a stable order: the order SexLab filled its slots.
        std::ranges::sort(slots, {}, &decltype(slots)::value_type::first);

        const auto bit = std::uint32_t{ 1 } << a_index;
        SceneInfo scene;
        scene.thread = a_index;
        scene.finishing = _stages.IsFinishing(a_index);
        for (const auto& [id, handle] : slots) {
            const auto actor = handle.get();
            if (!actor) {
                continue;
            }
            if (actor->IsChild()) {
                if ((_childThreads & bit) == 0) {
                    _childThreads |= bit;
                    logger::warn("Scene: thread {} includes a child actor, ignoring this scene", a_index);
                }
                return std::nullopt;
            }
            scene.involvesPlayer = scene.involvesPlayer || handle == playerHandle;
            scene.participants.push_back({ handle, Classify(actor.get()) });
        }
        _childThreads &= ~bit;
        if (scene.participants.empty()) {
            return std::nullopt;
        }
        return scene;
    }

    bool ThreadSceneProvider::Poll()
    {
        if (_threads.empty() || !RE::PlayerCharacter::GetSingleton()) {
            return false;
        }

        std::vector<SceneInfo> scenes;
        for (int i = 0; i < static_cast<int>(_threads.size()); ++i) {
            if (auto scene = ReadThread(i)) {
                scenes.push_back(std::move(*scene));
            } else {
                // Nothing left in the thread: a new scene there starts clean even if its setup event comes late.
                _stages.OnEmpty(i);
            }
        }
        if (scenes == _scenes) {
            return false;
        }

        for (const auto& scene : scenes) {
            const auto* old = FindThread(_scenes, scene.thread);
            if (!old) {
                logger::info("Scene started: thread={} actors=[{}]{}", scene.thread, Describe(scene), scene.involvesPlayer ? " (player)" : "");
            } else if (scene.finishing && !old->finishing) {
                logger::info("Scene ending: thread={}", scene.thread);
            } else if (scene.participants != old->participants) {
                logger::info("Scene changed: thread={} actors=[{}]", scene.thread, Describe(scene));
            }
        }
        for (const auto& old : _scenes) {
            if (!FindThread(scenes, old.thread)) {
                logger::info("Scene ended: thread={}", old.thread);
            }
        }
        _scenes = std::move(scenes);
        return true;
    }

    void ThreadSceneProvider::Reset()
    {
        _scenes.clear();
        _childThreads = 0;
        _stages.Reset();
        _dirty.store(true);
    }
}
