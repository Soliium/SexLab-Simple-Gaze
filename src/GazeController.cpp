#include "GazeController.h"

#include "Config.h"
#include "EyeTrack.h"
#include "Game.h"
#include "Hooks.h"
#include "Pulse.h"

namespace slsg
{
    namespace
    {
        constexpr auto PollInterval = 250ms;
        // If ProcessTracking hasn't applied a head gaze for this many frames (e.g. the scene disabled the actor's
        // AI), the frame hook applies it instead.
        constexpr std::uint64_t HookStaleFrames = 2;
        // Released eyes are handed back centred for a few face updates; the engine keeps the eyes wherever it was
        // last given them until its own tracking picks a new target.
        constexpr std::uint32_t EyeReleaseFrames = 3;

        std::string ActorName(RE::Actor* a_actor)
        {
            if (!a_actor) {
                return "<none>";
            }
            if (const char* name = a_actor->GetDisplayFullName(); name && *name) {
                return name;
            }
            if (const char* name = a_actor->GetName(); name && *name) {
                return name;
            }
            return std::format("{:08X}", a_actor->GetFormID());
        }

        RE::Actor* Resolve(const RE::ActorHandle& a_handle)
        {
            return a_handle.get().get();
        }
    }

    GazeController& GazeController::Get()
    {
        static GazeController singleton;
        return singleton;
    }

    void GazeController::Request(Action a_action)
    {
        _requests.fetch_or(static_cast<std::uint32_t>(a_action));
    }

    std::vector<RE::Actor*> GazeController::SceneActors(const SceneInfo& a_scene)
    {
        std::vector<RE::Actor*> actors;
        for (const auto& participant : a_scene.participants) {
            if (auto* actor = Resolve(participant.handle); actor && actor->Is3DLoaded()) {
                actors.push_back(actor);
            }
        }
        return actors;
    }

    const SceneInfo* GazeController::FindCurrentScene(const Settings& a_settings) const
    {
        const auto& scenes = Scene::Get().Scenes();

        // The selected actor's scene stays current while it lasts, so moving around doesn't swap scenes.
        if (_selected != 0) {
            for (const auto& scene : scenes) {
                if (!scene.finishing && std::ranges::any_of(SceneActors(scene), [&](RE::Actor* a_actor) { return a_actor->GetFormID() == _selected; })) {
                    return &scene;
                }
            }
        }

        for (const auto& scene : scenes) {
            if (!scene.finishing && scene.involvesPlayer) {
                return &scene;
            }
        }
        if (a_settings.onlyPlayerScenes) {
            return nullptr;
        }

        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return nullptr;
        }
        const auto origin = player->GetPosition();

        // The nearest NPC scene, at any distance. Only loaded actors count, so it's within the game's load range.
        const SceneInfo* best = nullptr;
        float bestDistance = std::numeric_limits<float>::max();
        for (const auto& scene : scenes) {
            if (scene.finishing) {
                continue;
            }
            for (auto* actor : SceneActors(scene)) {
                const float distance = origin.GetDistance(actor->GetPosition());
                if (distance < bestDistance) {
                    bestDistance = distance;
                    best = &scene;
                }
            }
        }
        return best;
    }

    GazeController::Membership GazeController::BuildMembership()
    {
        Membership membership;
        for (const auto& scene : Scene::Get().Scenes()) {
            auto& map = scene.finishing ? membership.finishing : membership.playing;
            for (auto* actor : SceneActors(scene)) {
                map[actor->GetFormID()] = scene.thread;
            }
        }
        return membership;
    }

    std::optional<RE::NiPoint3> GazeController::TargetPoint(const Channel& a_channel, bool a_forEyes)
    {
        switch (a_channel.mode) {
        case GazeMode::Camera:
            return HeadTrack::CameraPoint();
        case GazeMode::Actor:
            {
                auto* target = Resolve(a_channel.target);
                return a_forEyes ? EyeTrack::EyePoint(target) : HeadTrack::HeadPoint(target);
            }
        default:
            return std::nullopt;
        }
    }

    std::string GazeController::DescribeGaze(RE::FormID a_actorID) const
    {
        const auto it = _states.find(a_actorID);
        if (it == _states.end() || !it->second.Active()) {
            return "off";
        }

        const auto text = [](const Channel& a_channel) -> std::string {
            switch (a_channel.mode) {
            case GazeMode::Camera:
                return "camera";
            case GazeMode::Actor:
                return ActorName(Resolve(a_channel.target));
            default:
                return "off";
            }
        };

        const auto& state = it->second;
        if (!state.eyes.Active()) {
            return state.head.mode == GazeMode::Actor ? std::format("looking at {}", text(state.head)) : text(state.head);
        }
        return std::format("head: {}, eyes: {}", text(state.head), text(state.eyes));
    }

    HeadTrack::ReleaseContext GazeController::ReleaseContext() const
    {
        return { Scene::Get().ManagesIsNPC(), _playerNaturalIsNPC };
    }

    void GazeController::PublishCounts()
    {
        _activeHeads = static_cast<std::size_t>(std::ranges::count_if(_states, [](const auto& a_pair) { return a_pair.second.head.Active(); }));
    }

    bool GazeController::ApplyHead(GazeState& a_state, RE::Actor* a_actor)
    {
        const auto point = TargetPoint(a_state.head, false);
        return point && HeadTrack::Apply(a_actor, *point, a_state.hold, _allowSpine.load(std::memory_order_relaxed));
    }

    void GazeController::PublishEyes(const Settings& a_settings)
    {
        std::vector<EyeTrack::Entry> entries;

        for (auto& [id, state] : _states) {
            if (!state.eyes.Active()) {
                continue;
            }
            auto* actor = Resolve(state.actor);
            if (!actor || !actor->Is3DLoaded()) {
                continue;
            }
            const auto point = TargetPoint(state.eyes, true);
            if (!point) {
                continue;
            }
            if (const auto angles = EyeTrack::Compute(actor, *point, a_settings.invertEyeHeading, a_settings.invertEyePitch)) {
                entries.push_back({ actor->GetFaceGenAnimationData(), *angles });
            }
        }

        for (auto it = _eyeReleases.begin(); it != _eyeReleases.end();) {
            if (auto* actor = Resolve(it->actor); actor && actor->Is3DLoaded() && it->framesLeft > 0) {
                const auto* face = actor->GetFaceGenAnimationData();
                if (std::ranges::none_of(entries, [&](const EyeTrack::Entry& a_entry) { return a_entry.face == face; })) {
                    entries.push_back({ face, {} });
                }
                --it->framesLeft;
                ++it;
            } else {
                it = _eyeReleases.erase(it);
            }
        }

        // Nothing to drive and nothing driven: skip the table rebuild on every idle frame.
        if (entries.empty() && !_eyesPublished) {
            return;
        }
        _eyesPublished = !entries.empty();
        EyeTrack::Publish(std::move(entries));
    }

    void GazeController::ReleaseHead(GazeState& a_state, HeadTrack::ReleaseMode a_mode, std::string_view a_reason)
    {
        if (a_state.head.Active() || a_state.hold.acquired) {
            auto* actor = Resolve(a_state.actor);
            logger::debug("Gaze: releasing the head of {} ({:08X}): {}", ActorName(actor), a_state.actorID, a_reason);
            HeadTrack::Release(actor, a_state.hold, actor ? a_mode : HeadTrack::ReleaseMode::NoWrite, ReleaseContext());
        }
        a_state.head = {};
    }

    void GazeController::ReleaseEyes(GazeState& a_state, bool a_noWrite, std::string_view a_reason)
    {
        if (a_state.eyes.Active()) {
            logger::debug("Gaze: releasing the eyes of {:08X}: {}", a_state.actorID, a_reason);
            if (!a_noWrite) {
                _eyeReleases.push_back({ a_state.actor, EyeReleaseFrames });
            }
        }
        a_state.eyes = {};
    }

    void GazeController::ReleaseState(GazeState& a_state, HeadTrack::ReleaseMode a_mode, std::string_view a_reason)
    {
        ReleaseHead(a_state, a_mode, a_reason);
        ReleaseEyes(a_state, a_mode == HeadTrack::ReleaseMode::NoWrite, a_reason);
    }

    void GazeController::ClearAll(std::string_view a_reason, bool a_noWrite)
    {
        if (!_states.empty()) {
            logger::info("Gaze: clearing {} gaze(s): {}", _states.size(), a_reason);
        }

        Membership membership;
        if (!a_noWrite && !_states.empty()) {
            Scene::Get().Poll();
            membership = BuildMembership();
        }

        for (auto& [id, state] : _states) {
            auto mode = HeadTrack::ReleaseMode::NoWrite;
            if (!a_noWrite) {
                const bool inScene = membership.playing.contains(id) || membership.finishing.contains(id);
                mode = inScene ? HeadTrack::ReleaseMode::RestorePrior : HeadTrack::ReleaseMode::SceneExit;
            }
            ReleaseState(state, mode, a_reason);
        }
        _states.clear();
        _selected = 0;
        if (a_noWrite) {
            _eyeReleases.clear();
            EyeTrack::Publish({});
            _eyesPublished = false;
        }
        PublishCounts();
    }

    void GazeController::RunActions(std::uint32_t a_actions, const Settings& a_settings)
    {
        Scene::Get().Poll();
        Validate();
        if (a_actions & static_cast<std::uint32_t>(Action::CycleActor)) {
            CycleActor(a_settings);
        }
        if (a_actions & static_cast<std::uint32_t>(Action::CycleHead)) {
            CycleChannel(a_settings, false);
        }
        if (a_actions & static_cast<std::uint32_t>(Action::CycleEyes)) {
            if (EyeTrack::Installed()) {
                CycleChannel(a_settings, true);
            } else {
                Notify("Gaze: eye control unavailable (see " MOD_NAME ".log)");
            }
        }
    }

    void GazeController::CycleActor(const Settings& a_settings)
    {
        const auto* scene = FindCurrentScene(a_settings);
        const auto actors = scene ? SceneActors(*scene) : std::vector<RE::Actor*>{};
        if (actors.empty()) {
            Notify("Gaze: no active scene");
            return;
        }

        const auto current = std::ranges::find_if(actors, [&](RE::Actor* a_actor) { return a_actor->GetFormID() == _selected; });
        const auto index = current == actors.end() ? std::nullopt : std::optional{ static_cast<std::size_t>(current - actors.begin()) };
        auto* selected = actors[*core::NextIndex(index, actors.size())];
        _selected = selected->GetFormID();

        logger::debug("Gaze: selected {} ({:08X}) in thread {} ({} actors)", ActorName(selected), _selected, scene->thread, actors.size());
        Notify(std::format("Gaze: selected {} ({})", ActorName(selected), DescribeGaze(_selected)));
        if (a_settings.selectionPulse) {
            Pulse::Start(selected);
        }
    }

    void GazeController::CycleChannel(const Settings& a_settings, bool a_eyes)
    {
        const auto* scene = FindCurrentScene(a_settings);
        const auto actors = scene ? SceneActors(*scene) : std::vector<RE::Actor*>{};
        if (actors.empty()) {
            Notify("Gaze: no active scene");
            return;
        }

        auto it = std::ranges::find_if(actors, [&](RE::Actor* a_actor) { return a_actor->GetFormID() == _selected; });
        if (it == actors.end()) {
            it = actors.begin();
            _selected = (*it)->GetFormID();
        }
        auto* gazer = *it;

        // Off -> camera -> scene actors in position order (skipping the gazer) -> off.
        std::vector<RE::Actor*> targets;
        for (auto* actor : actors) {
            if (actor != gazer) {
                targets.push_back(actor);
            }
        }

        std::size_t current = core::GazeOff;
        if (const auto state = _states.find(_selected); state != _states.end()) {
            const auto& channel = a_eyes ? state->second.eyes : state->second.head;
            if (channel.mode == GazeMode::Camera) {
                current = core::GazeCamera;
            } else if (channel.mode == GazeMode::Actor) {
                const auto target = std::ranges::find_if(targets, [&](RE::Actor* a_actor) { return a_actor->GetFormID() == channel.targetID; });
                current = target == targets.end() ? core::GazeOff : core::GazeFirstActor + static_cast<std::size_t>(target - targets.begin());
            }
        }
        const auto next = core::NextGazeOption(current, targets.size());
        const auto prefix = std::format("Gaze: {}{} -> ", ActorName(gazer), a_eyes ? " eyes" : "");

        if (next == core::GazeOff) {
            if (auto state = _states.find(_selected); state != _states.end()) {
                if (a_eyes) {
                    ReleaseEyes(state->second, false, "cycled to off");
                } else {
                    ReleaseHead(state->second, HeadTrack::ReleaseMode::RestorePrior, "cycled to off");
                }
                if (!state->second.Active()) {
                    _states.erase(state);
                }
            }
            Notify(prefix + "off");
        } else {
            auto& state = _states[_selected];
            state.actor = gazer->GetHandle();
            state.actorID = _selected;
            auto& channel = a_eyes ? state.eyes : state.head;
            if (next == core::GazeCamera) {
                channel = { GazeMode::Camera, {}, 0 };
                Notify(prefix + "camera");
            } else {
                auto* target = targets[next - core::GazeFirstActor];
                channel = { GazeMode::Actor, target->GetHandle(), target->GetFormID() };
                Notify(prefix + ActorName(target));
            }
        }
        PublishCounts();
    }

    void GazeController::Validate()
    {
        const auto membership = BuildMembership();

        for (auto it = _states.begin(); it != _states.end();) {
            auto& state = it->second;
            auto* actor = Resolve(state.actor);
            const auto self = membership.playing.find(state.actorID);

            if (!actor || !actor->Is3DLoaded()) {
                ReleaseState(state, HeadTrack::ReleaseMode::NoWrite, "actor unloaded");
            } else if (membership.finishing.contains(state.actorID)) {
                // SexLab P+ is ending the scene but hasn't unlocked anyone yet: giving back what it set
                // lets its unlock restore head tracking as it normally would.
                ReleaseState(state, HeadTrack::ReleaseMode::RestorePrior, "scene is ending");
            } else if (self == membership.playing.end()) {
                ReleaseState(state, HeadTrack::ReleaseMode::SceneExit, "actor left the scene / scene ended");
            } else {
                const auto targetGone = [&](const Channel& a_channel) {
                    if (a_channel.mode != GazeMode::Actor) {
                        return false;
                    }
                    const auto target = membership.playing.find(a_channel.targetID);
                    return target == membership.playing.end() || target->second != self->second;
                };
                if (targetGone(state.head)) {
                    ReleaseHead(state, HeadTrack::ReleaseMode::RestorePrior, "head target left the scene");
                }
                if (targetGone(state.eyes)) {
                    ReleaseEyes(state, false, "eye target left the scene");
                }
            }

            if (!state.Active()) {
                it = _states.erase(it);
            } else {
                ++it;
            }
        }
        PublishCounts();

        if (_selected != 0 && !membership.playing.contains(_selected)) {
            logger::debug("Gaze: selection {:08X} cleared (no longer in a scene)", _selected);
            _selected = 0;
        }

        // Remember the player's IsNPC outside of scenes, so a framework-managed value can be put back correctly
        // if the player's scene ends without the framework's end event.
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (player && !Scene::Get().IsAnimating(player) && !_states.contains(player->GetFormID())) {
            if (const auto isNPC = HeadTrack::ReadIsNPC(player)) {
                _playerNaturalIsNPC = *isNPC;
            }
        }
    }

    void GazeController::OnProcessTracking(RE::Actor* a_actor)
    {
        if (_activeHeads.load(std::memory_order_relaxed) == 0 || !a_actor) {
            return;
        }

        std::unique_lock lock(_lock, std::defer_lock);
        if (Hooks::IsMainThread()) {
            lock.lock();
        } else if (!lock.try_lock()) {
            return;
        }

        const auto it = _states.find(a_actor->GetFormID());
        if (it == _states.end() || !it->second.head.Active() || Resolve(it->second.actor) != a_actor) {
            return;
        }
        if (ApplyHead(it->second, a_actor)) {
            it->second.lastHookFrame = _frame.load(std::memory_order_relaxed);
        }
    }

    void GazeController::Update()
    {
        const auto settings = Config::Get();
        if (_idle.load(std::memory_order_relaxed) && !settings->enabled) {
            return;
        }

        const auto frame = _frame.fetch_add(1, std::memory_order_relaxed) + 1;
        const std::scoped_lock lock(_lock);
        _allowSpine = settings->allowSpineTracking;

        if (!settings->enabled) {
            _requests.store(0);
            Pulse::Stop();
            if (_wasEnabled) {
                ClearAll("mod disabled", false);
                _wasEnabled = false;
            }
            PublishEyes(*settings);  // hands released eyes back over a few frames
            if (_eyeReleases.empty() && !_eyesPublished) {
                _idle = true;
                logger::debug("Gaze: idle while disabled");
            }
            return;
        }
        _idle = false;
        _wasEnabled = true;

        if (settings->selectionPulse) {
            Pulse::Update();
        } else {
            Pulse::Stop();
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded()) {
            _requests.store(0);
            return;
        }

        if (auto* cell = player->GetParentCell(); cell != _lastCell) {
            if (_lastCell && (!_states.empty() || _selected != 0)) {
                ClearAll("cell changed", false);
            }
            _lastCell = cell;
        }

        auto& provider = Scene::Get();
        const auto now = std::chrono::steady_clock::now();
        if (provider.ConsumeDirty() || now >= _nextPoll) {
            _nextPoll = now + PollInterval;
            provider.Poll();
            Validate();
        }

        if (const auto actions = _requests.exchange(0)) {
            RunActions(actions, *settings);
        }

        // Fallback feed for head gazes the ProcessTracking hook didn't apply recently.
        for (auto& [id, state] : _states) {
            if (!state.head.Active() || frame - state.lastHookFrame <= HookStaleFrames) {
                continue;
            }
            if (auto* actor = Resolve(state.actor); actor && actor->Is3DLoaded()) {
                ApplyHead(state, actor);
            }
        }

        PublishEyes(*settings);
    }

    void GazeController::OnGameLoad()
    {
        // The world (and every behaviour graph and face) is rebuilt; there's nothing to restore.
        const std::scoped_lock lock(_lock);
        _requests.store(0);
        Pulse::Stop();
        ClearAll("game load", true);
        Scene::Get().Reset();
        _lastCell = nullptr;
        _nextPoll = {};
    }
}
