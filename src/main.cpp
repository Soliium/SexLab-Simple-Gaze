#include "Config.h"
#include "EyeTrack.h"
#include "GazeController.h"
#include "Hooks.h"
#include "Input.h"
#include "Menu.h"
#include "SexLab/ISceneProvider.h"

namespace
{
    void InitLog()
    {
        auto directory = logger::log_directory();
        if (!directory) {
            return;
        }
        *directory /= MOD_NAME ".log";
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(directory->string(), true);
        auto log = std::make_shared<spdlog::logger>("global log", std::move(sink));
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(log));
        spdlog::set_pattern("[%H:%M:%S.%e] [%l] %v");
    }

    void ReloadConfig()
    {
        slsg::Config::Load();
        slsg::Config::ApplyLogLevel();
    }

    void OnMessage(SKSE::MessagingInterface::Message* a_message)
    {
        switch (a_message->type) {
        case SKSE::MessagingInterface::kPostLoad:
            slsg::Hooks::InstallTrackingHooks();
            slsg::Menu::Register();
            break;
        case SKSE::MessagingInterface::kDataLoaded:
            slsg::Scene::Initialize();
            slsg::Input::Register();
            break;
        case SKSE::MessagingInterface::kPreLoadGame:
            ReloadConfig();
            slsg::GazeController::Get().OnGameLoad();
            break;
        case SKSE::MessagingInterface::kNewGame:
            ReloadConfig();
            slsg::GazeController::Get().OnGameLoad();
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
            slsg::GazeController::Get().OnGameLoad();
            break;
        default:
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse, { .log = false });
    InitLog();
    logger::info("{} {} loaded (Skyrim {}, {})", MOD_NAME, MOD_VERSION_STRING, REL::Module::get().version().string("."sv),
        REL::Module::IsAE() ? "AE" : "SE");

    ReloadConfig();
    slsg::Hooks::InstallFrameHook();
    if (!slsg::EyeTrack::Install()) {
        logger::warn("Eyes: eye gaze is off (head gaze still works)");
    }

    if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage)) {
        logger::error("Messaging registration failed");
        return false;
    }
    return true;
}
