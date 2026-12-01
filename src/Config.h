#pragma once

#include "Core.h"

namespace slsg
{
    // Every setting. Read with Config::Get(), change with Config::Modify().
    // Defaults live only in the definitions below; Config::Defaults() fills this struct from them.
    struct Settings
    {
        bool enabled{};
        bool notifications{};
        bool selectionPulse{};
        bool onlyPlayerScenes{};
        bool allowSpineTracking{};
        bool invertEyeHeading{};
        bool invertEyePitch{};
        bool debugLogging{};

        std::uint32_t cycleActorKey{};
        std::uint32_t cycleGazeKey{};
        std::uint32_t cycleEyesKey{};
        std::uint32_t modifierKey{};
    };

    namespace Config
    {
        // One definition per setting: INI location, menu label, default, range and tooltip.
        // Every setting on the menu has a tooltip, shown on its (?) marker.
        struct BoolDef
        {
            const char* section;
            const char* key;
            const char* label;
            const char* comment;
            const char* tooltip;
            bool Settings::*member;
            bool def;
        };

        struct KeyDef
        {
            const char* section;
            const char* key;
            const char* label;
            const char* comment;
            const char* tooltip;
            std::uint32_t Settings::*member;
            std::uint32_t def;
        };

        // Don't rename sections or keys: existing INIs rely on them. Renamed keys are read through the Old*Key names below.
        inline constexpr BoolDef Enabled{ "General", "bEnabled", "Enabled",
            "; Master switch. 0 = off",
            "Turns the mod on or off.",
            &Settings::enabled, true };
        inline constexpr BoolDef Notifications{ "General", "bNotifications", "Notifications",
            "; Corner message when you press a key. 0 = off",
            "Shows a corner message (\"Gaze: ...\") when you press one of the keys.",
            &Settings::notifications, true };
        inline constexpr BoolDef SelectionPulse{ "General", "bSelectionPulse", "Selection pulse",
            "; Short white flash on the actor you select. 0 = off",
            "Briefly flashes the actor you select with the cycle actor key white, so you can see who it is.",
            &Settings::selectionPulse, true };
        inline constexpr BoolDef OnlyPlayerScenes{ "General", "bOnlyPlayerScenes", "Only player scenes",
            "; Mod only acts on a scene the player is in. 0 = the nearest NPC scene works too",
            "Mod only acts on a scene you're part of. Off: the nearest NPC scene works too.",
            &Settings::onlyPlayerScenes, false };
        inline constexpr BoolDef AllowSpineTracking{ "General", "bAllowSpineTracking", "Spine follows gaze",
            "; Torso twists toward the target too. 0 = head and neck only",
            "Lets the torso twist toward the target too. Off keeps the animation's pose and turns only the head and neck. Default off.",
            &Settings::allowSpineTracking, false };
        inline constexpr BoolDef InvertEyeHeading{ "General", "bInvertEyeHeading", "Invert eyes left/right",
            "; Flip eye gaze left/right. 0 = off",
            "Flip eye gaze left/right. Makes the actor look away. Default off.",
            &Settings::invertEyeHeading, false };
        inline constexpr BoolDef InvertEyePitch{ "General", "bInvertEyePitch", "Invert eyes up/down",
            "; Flip eye gaze up/down. 0 = off",
            "Flip eye gaze up/down. Makes the actor look away. Default off.",
            &Settings::invertEyePitch, false };
        inline constexpr BoolDef DebugLogging{ "General", "bDebugLogging", "Debug logging",
            "; Debug logging. 0 = off",
            "Writes extra detail to " MOD_NAME ".log. Leave it off unless you're reporting a problem.",
            &Settings::debugLogging, false };
        // Read when bDebugLogging is missing, and removed on the next save.
        inline constexpr auto OldDebugLogKey = "bDebugLog";
        // No longer used (the nearest scene is picked at any distance); removed on the next save.
        inline constexpr auto OldSceneRadiusKey = "fSceneSearchRadius";

        inline constexpr KeyDef CycleActorKey{ "Keys", "iCycleActorKey", "Cycle actor key",
            "; Selects the next actor in the scene. 0 = unbound. https://ck.uesp.net/wiki/Input_Script#DXScanCodes",
            "Selects the next actor in the current scene, wrapping around.",
            &Settings::cycleActorKey, 59 };
        inline constexpr KeyDef CycleGazeKey{ "Keys", "iCycleGazeKey", "Head gaze key",
            "; Head of the selected actor: off, camera, each other actor. 0 = unbound. https://ck.uesp.net/wiki/Input_Script#DXScanCodes",
            "Steps the selected actor's head through: off, camera, then each other actor in the scene.",
            &Settings::cycleGazeKey, 60 };
        inline constexpr KeyDef CycleEyesKey{ "Keys", "iCycleEyesKey", "Eye gaze key",
            "; Eyes of the selected actor, separate from the head. 0 = unbound. https://ck.uesp.net/wiki/Input_Script#DXScanCodes",
            "Steps the selected actor's eyes through the same list, separately from the head.",
            &Settings::cycleEyesKey, 61 };
        inline constexpr KeyDef ModifierKey{ "Keys", "iModifierKey", "Modifier key",
            "; Must be held with the keys above. 0 = none, 42 = Left Shift. https://ck.uesp.net/wiki/Input_Script#DXScanCodes",
            "If set, hold it down for the three keys above to work. None = not needed.",
            &Settings::modifierKey, 0 };

        inline constexpr std::array<const KeyDef*, 4> AllKeys{ &CycleActorKey, &CycleGazeKey, &CycleEyesKey, &ModifierKey };

        // Current settings. Cheap, safe from any thread, and never changes under the caller.
        [[nodiscard]] std::shared_ptr<const Settings> Get();

        // Every setting at its default, taken from the definitions above.
        [[nodiscard]] Settings Defaults();

        // Writes a fresh INI with every default and comment. The build uses it to make the packaged INI,
        // and Load() uses it when the INI is missing, so the two are always identical.
        bool WriteDefaultIni(const std::filesystem::path& a_path);

        // Reads the INI, creating it with defaults if it's missing. Called at startup and on every game load.
        void Load();

        // Applies a change. a_save = false skips writing the INI.
        void Modify(const std::function<void(Settings&)>& a_change, bool a_save = true);

        // Writes every setting to the INI. Unknown keys already in the file are kept.
        void Save();

        // Sets the spdlog level from bDebugLogging.
        void ApplyLogLevel();
    }
}
