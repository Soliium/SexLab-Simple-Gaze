#include "Config.h"

#include <SimpleIni.h>

#include <fstream>

namespace slsg::Config
{
    namespace
    {
        constexpr auto IniPath = "Data/SKSE/Plugins/" MOD_NAME ".ini";

        std::atomic<std::shared_ptr<const Settings>> g_settings{ std::make_shared<const Settings>(Defaults()) };
        std::mutex g_writeLock;

        bool ReadBool(const CSimpleIniA& a_ini, const BoolDef& a_def)
        {
            return a_ini.GetBoolValue(a_def.section, a_def.key, a_def.def);
        }

        // bDebugLogging was bDebugLog in earlier builds.
        bool ReadDebugLogging(const CSimpleIniA& a_ini)
        {
            if (!a_ini.GetValue(DebugLogging.section, DebugLogging.key) && a_ini.GetValue(DebugLogging.section, OldDebugLogKey)) {
                return a_ini.GetBoolValue(DebugLogging.section, OldDebugLogKey, DebugLogging.def);
            }
            return ReadBool(a_ini, DebugLogging);
        }

        // SimpleIni reads decimal, and hex with a 0x prefix.
        std::uint32_t ReadKey(const CSimpleIniA& a_ini, const KeyDef& a_def)
        {
            const auto value = a_ini.GetLongValue(a_def.section, a_def.key, static_cast<long>(a_def.def));
            if (value < 0 || value > static_cast<long>(core::MaxKeyboardKey)) {
                logger::warn("Config: {} = {} isn't a keyboard scan code (0-255), using {}", a_def.key, value, a_def.def);
                return a_def.def;
            }
            return static_cast<std::uint32_t>(value);
        }

        // Re-adds the key so it gets the current comment and the canonical order. Keys this mod
        // doesn't know stay where they are.
        void Write(CSimpleIniA& a_ini, const char* a_section, const char* a_key, const std::string& a_value, const char* a_comment)
        {
            a_ini.Delete(a_section, a_key);
            a_ini.SetValue(a_section, a_key, a_value.c_str(), a_comment);
        }

        // SimpleIni puts a blank line before every comment. Keep one only before each section.
        std::string Compact(const std::string& a_text)
        {
            std::string result;
            std::size_t start = 0;
            while (start < a_text.size()) {
                auto end = a_text.find('\n', start);
                if (end == std::string::npos) {
                    end = a_text.size();
                }
                const auto line = core::Trim(std::string_view(a_text).substr(start, end - start));
                start = end + 1;
                if (line.empty()) {
                    continue;
                }
                if (line.front() == '[' && !result.empty()) {
                    result += '\n';
                }
                result += line;
                result += '\n';
            }
            return result;
        }

        bool WriteFile(const CSimpleIniA& a_ini, const std::filesystem::path& a_path)
        {
            std::string text;
            if (a_ini.Save(text) < 0) {
                return false;
            }
            std::error_code error;
            std::filesystem::create_directories(a_path.parent_path(), error);
            std::ofstream file(a_path, std::ios::trunc);
            file << Compact(text);
            return static_cast<bool>(file);
        }

        // Missing keys read as their defaults, so an empty INI gives Defaults().
        Settings Read(const CSimpleIniA& a_ini)
        {
            Settings settings;
            settings.enabled = ReadBool(a_ini, Enabled);
            settings.notifications = ReadBool(a_ini, Notifications);
            settings.selectionPulse = ReadBool(a_ini, SelectionPulse);
            settings.onlyPlayerScenes = ReadBool(a_ini, OnlyPlayerScenes);
            settings.allowSpineTracking = ReadBool(a_ini, AllowSpineTracking);
            settings.invertEyeHeading = ReadBool(a_ini, InvertEyeHeading);
            settings.invertEyePitch = ReadBool(a_ini, InvertEyePitch);
            settings.debugLogging = ReadDebugLogging(a_ini);
            for (const auto* def : AllKeys) {
                settings.*def->member = ReadKey(a_ini, *def);
            }
            return settings;
        }

        // True if any key the mod writes is missing, so the file needs the current layout.
        bool MissingKeys(const CSimpleIniA& a_ini)
        {
            for (const auto* def : { &Enabled, &Notifications, &SelectionPulse, &OnlyPlayerScenes, &AllowSpineTracking, &InvertEyeHeading, &InvertEyePitch, &DebugLogging }) {
                if (!a_ini.GetValue(def->section, def->key)) {
                    return true;
                }
            }
            if (a_ini.GetValue(Enabled.section, OldSceneRadiusKey)) {
                return true;
            }
            return std::ranges::any_of(AllKeys, [&](const KeyDef* a_def) { return !a_ini.GetValue(a_def->section, a_def->key); });
        }

        // a_merge keeps whatever else is already in the file (unknown keys); otherwise it starts empty.
        bool WriteSettings(const Settings& a_settings, const std::filesystem::path& a_path, bool a_merge)
        {
            CSimpleIniA ini;
            ini.SetUnicode();
            if (a_merge && std::filesystem::exists(a_path)) {
                ini.LoadFile(a_path.c_str());
            }
            ini.Delete(DebugLogging.section, OldDebugLogKey);
            ini.Delete(Enabled.section, OldSceneRadiusKey);

            const auto writeBool = [&](const BoolDef& a_def) {
                Write(ini, a_def.section, a_def.key, a_settings.*a_def.member ? "1" : "0", a_def.comment);
            };

            writeBool(Enabled);
            writeBool(Notifications);
            writeBool(SelectionPulse);
            writeBool(OnlyPlayerScenes);
            writeBool(AllowSpineTracking);
            writeBool(InvertEyeHeading);
            writeBool(InvertEyePitch);
            writeBool(DebugLogging);
            for (const auto* def : AllKeys) {
                Write(ini, def->section, def->key, std::to_string(a_settings.*def->member), def->comment);
            }

            if (!WriteFile(ini, a_path)) {
                logger::error("Config: could not save {}", a_path.string());
                return false;
            }
            logger::debug("Config: saved");
            return true;
        }

        void SaveLocked(const Settings& a_settings)
        {
            WriteSettings(a_settings, IniPath, true);
        }

        void WarnSharedKeys(const Settings& a_settings)
        {
            for (std::size_t i = 0; i < AllKeys.size(); ++i) {
                for (std::size_t j = i + 1; j < AllKeys.size(); ++j) {
                    const auto key = a_settings.*AllKeys[i]->member;
                    if (key != core::UnboundKey && key == a_settings.*AllKeys[j]->member) {
                        logger::warn("Config: {} and {} share key {}, only the first one works", AllKeys[i]->key, AllKeys[j]->key, key);
                    }
                }
            }
        }
    }

    std::shared_ptr<const Settings> Get()
    {
        return g_settings.load();
    }

    Settings Defaults()
    {
        return Read(CSimpleIniA{});
    }

    bool WriteDefaultIni(const std::filesystem::path& a_path)
    {
        return WriteSettings(Defaults(), a_path, false);
    }

    void Load()
    {
        const std::scoped_lock lock(g_writeLock);

        CSimpleIniA ini;
        ini.SetUnicode();
        const bool exists = std::filesystem::exists(IniPath);
        bool readable = true;
        if (exists && ini.LoadFile(IniPath) < 0) {
            logger::warn("Config: could not read {}, using defaults", IniPath);
            readable = false;
        }

        const auto settings = std::make_shared<Settings>(Read(ini));
        WarnSharedKeys(*settings);

        logger::info("Config: enabled={} notifications={} pulse={} onlyPlayerScenes={} spine={} invertEyes(h={}, p={}) debug={}",
            settings->enabled, settings->notifications, settings->selectionPulse, settings->onlyPlayerScenes, settings->allowSpineTracking,
            settings->invertEyeHeading, settings->invertEyePitch, settings->debugLogging);
        logger::info("Config: keys actor={} head={} eyes={} modifier={}", core::KeyName(settings->cycleActorKey),
            core::KeyName(settings->cycleGazeKey), core::KeyName(settings->cycleEyesKey), core::KeyName(settings->modifierKey));

        g_settings.store(settings);
        if (!exists) {
            logger::info("Config: {} not found, creating it with defaults", IniPath);
            WriteDefaultIni(IniPath);
        } else if (readable && MissingKeys(ini)) {
            // An INI from an earlier build: rewrite it with every key, keeping its values and dropping old ones.
            logger::info("Config: adding missing keys to {}", IniPath);
            SaveLocked(*settings);
        }
    }

    void Modify(const std::function<void(Settings&)>& a_change, bool a_save)
    {
        const std::scoped_lock lock(g_writeLock);
        auto settings = std::make_shared<Settings>(*g_settings.load());
        a_change(*settings);
        g_settings.store(settings);
        if (a_save) {
            SaveLocked(*settings);
        }
    }

    void Save()
    {
        const std::scoped_lock lock(g_writeLock);
        SaveLocked(*g_settings.load());
    }

    void ApplyLogLevel()
    {
        const auto level = Get()->debugLogging ? spdlog::level::debug : spdlog::level::info;
        spdlog::set_level(level);
        spdlog::flush_on(level);
    }
}
