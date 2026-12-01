#pragma once

// Game-independent logic, kept free of CommonLib so it can be tested outside Skyrim.

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace slsg::core
{
    // Next index when cycling, wrapping around. With no current selection it starts at the first entry.
    [[nodiscard]] inline std::optional<std::size_t> NextIndex(std::optional<std::size_t> a_current, std::size_t a_count)
    {
        if (a_count == 0) {
            return std::nullopt;
        }
        if (!a_current || *a_current >= a_count) {
            return std::size_t{ 0 };
        }
        return (*a_current + 1) % a_count;
    }

    // Strength (0 to 1) of a pulse a_elapsed seconds after it started: rises from 0 to 1 and back to 0
    // over a_duration seconds. 0 before the start and once it's over.
    [[nodiscard]] inline float PulseIntensity(float a_elapsed, float a_duration)
    {
        if (a_duration <= 0.0f || a_elapsed <= 0.0f || a_elapsed >= a_duration) {
            return 0.0f;
        }
        constexpr float pi = 3.14159265f;
        return std::sin(pi * a_elapsed / a_duration);
    }

    // Gaze options of one channel, in cycling order: 0 = off, 1 = camera, 2 + i = the i-th other actor.
    inline constexpr std::size_t GazeOff = 0;
    inline constexpr std::size_t GazeCamera = 1;
    inline constexpr std::size_t GazeFirstActor = 2;

    // The option after a_current, wrapping back to off after the last actor.
    [[nodiscard]] constexpr std::size_t NextGazeOption(std::size_t a_current, std::size_t a_actorCount)
    {
        return (a_current + 1) % (GazeFirstActor + a_actorCount);
    }

    // Eye angles as the engine's face data stores them: radians relative to the head,
    // heading > 0 = looking right, pitch > 0 = looking up.
    struct EyeAngles
    {
        float heading{ 0.0f };
        float pitch{ 0.0f };
    };

    // The engine's own eye range (also the range of the LookLeft/Right/Up/Down morphs).
    inline constexpr float EyeHeadingLimit = 0.489f;
    inline constexpr float EyePitchLimit = 0.349f;

    // Angles to look along a direction given in the head's frame (right, forward, up), clamped to the eye range.
    // Nothing when the target is closer than one unit.
    [[nodiscard]] inline std::optional<EyeAngles> EyeAnglesFor(float a_right, float a_forward, float a_up, bool a_invertHeading, bool a_invertPitch)
    {
        if (a_right * a_right + a_forward * a_forward + a_up * a_up < 1.0f) {
            return std::nullopt;
        }
        EyeAngles angles;
        angles.heading = std::atan2(a_right, a_forward);
        angles.pitch = std::atan2(a_up, std::sqrt(a_right * a_right + a_forward * a_forward));
        if (a_invertHeading) {
            angles.heading = -angles.heading;
        }
        if (a_invertPitch) {
            angles.pitch = -angles.pitch;
        }
        angles.heading = std::clamp(angles.heading, -EyeHeadingLimit, EyeHeadingLimit);
        angles.pitch = std::clamp(angles.pitch, -EyePitchLimit, EyePitchLimit);
        return angles;
    }

    [[nodiscard]] inline std::string_view Trim(std::string_view a_text)
    {
        constexpr std::string_view whitespace = " \t\r\n";
        const auto first = a_text.find_first_not_of(whitespace);
        if (first == std::string_view::npos) {
            return {};
        }
        return a_text.substr(first, a_text.find_last_not_of(whitespace) - first + 1);
    }

    // Thread index from a SexLab event's string argument, if it's a whole number below a_count.
    [[nodiscard]] inline std::optional<int> ParseThreadIndex(std::string_view a_text, int a_count)
    {
        int value = -1;
        const auto end = a_text.data() + a_text.size();
        const auto [last, error] = std::from_chars(a_text.data(), end, value);
        if (a_text.empty() || error != std::errc{} || last != end || value < 0 || value >= a_count) {
            return std::nullopt;
        }
        return value;
    }

    // Which SexLab threads have started ending, from their events. Atomic, because events arrive
    // on Papyrus threads and are read on the main thread.
    //
    // A thread is finishing from SSL_CLEAR_Thread<N> (SexLab P+) until it sets up a new scene or its
    // actors are gone, since events can arrive out of order.
    class ThreadStages
    {
    public:
        void OnSetup(int a_thread) { _finishing.fetch_and(~Bit(a_thread)); }      // AnimationStarting
        void OnFinishing(int a_thread) { _finishing.fetch_or(Bit(a_thread)); }    // SSL_CLEAR_Thread<N>
        void OnEmpty(int a_thread) { _finishing.fetch_and(~Bit(a_thread)); }      // no actors left in the thread
        void Reset() { _finishing.store(0); }

        [[nodiscard]] bool IsFinishing(int a_thread) const { return a_thread >= 0 && (_finishing.load() & Bit(a_thread)) != 0; }

    private:
        [[nodiscard]] static constexpr std::uint32_t Bit(int a_thread) { return std::uint32_t{ 1 } << a_thread; }

        std::atomic<std::uint32_t> _finishing{ 0 };
    };

    // Rank on SexLab's animating faction: 1 or 2 while in a scene, 0 after unlock, -1 once cleared
    // (sslActorAlias.psc in both SexLab 1.66b and P+).
    [[nodiscard]] constexpr bool IsAnimatingRank(int a_rank)
    {
        return a_rank >= 1;
    }

    [[nodiscard]] inline std::int64_t NowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    constexpr std::uint32_t UnboundKey = 0;
    constexpr std::uint32_t EscapeKey = 1;
    constexpr std::uint32_t MaxKeyboardKey = 255;

    // A DirectInput scan code as a readable label.
    [[nodiscard]] inline std::string KeyName(std::uint32_t a_key)
    {
        struct Entry
        {
            std::uint32_t key;
            std::string_view name;
        };
        static constexpr Entry names[]{
            { 0x01, "Esc" }, { 0x02, "1" }, { 0x03, "2" }, { 0x04, "3" }, { 0x05, "4" }, { 0x06, "5" }, { 0x07, "6" }, { 0x08, "7" },
            { 0x09, "8" }, { 0x0A, "9" }, { 0x0B, "0" }, { 0x0C, "-" }, { 0x0D, "=" }, { 0x0E, "Backspace" }, { 0x0F, "Tab" },
            { 0x10, "Q" }, { 0x11, "W" }, { 0x12, "E" }, { 0x13, "R" }, { 0x14, "T" }, { 0x15, "Y" }, { 0x16, "U" }, { 0x17, "I" },
            { 0x18, "O" }, { 0x19, "P" }, { 0x1A, "[" }, { 0x1B, "]" }, { 0x1C, "Enter" }, { 0x1D, "Left Ctrl" },
            { 0x1E, "A" }, { 0x1F, "S" }, { 0x20, "D" }, { 0x21, "F" }, { 0x22, "G" }, { 0x23, "H" }, { 0x24, "J" }, { 0x25, "K" },
            { 0x26, "L" }, { 0x27, ";" }, { 0x28, "'" }, { 0x29, "`" }, { 0x2A, "Left Shift" }, { 0x2B, "\\" },
            { 0x2C, "Z" }, { 0x2D, "X" }, { 0x2E, "C" }, { 0x2F, "V" }, { 0x30, "B" }, { 0x31, "N" }, { 0x32, "M" }, { 0x33, "," },
            { 0x34, "." }, { 0x35, "/" }, { 0x36, "Right Shift" }, { 0x37, "Num *" }, { 0x38, "Left Alt" }, { 0x39, "Space" },
            { 0x3A, "Caps Lock" }, { 0x3B, "F1" }, { 0x3C, "F2" }, { 0x3D, "F3" }, { 0x3E, "F4" }, { 0x3F, "F5" }, { 0x40, "F6" },
            { 0x41, "F7" }, { 0x42, "F8" }, { 0x43, "F9" }, { 0x44, "F10" }, { 0x45, "Num Lock" }, { 0x46, "Scroll Lock" },
            { 0x47, "Num 7" }, { 0x48, "Num 8" }, { 0x49, "Num 9" }, { 0x4A, "Num -" }, { 0x4B, "Num 4" }, { 0x4C, "Num 5" },
            { 0x4D, "Num 6" }, { 0x4E, "Num +" }, { 0x4F, "Num 1" }, { 0x50, "Num 2" }, { 0x51, "Num 3" }, { 0x52, "Num 0" },
            { 0x53, "Num ." }, { 0x56, "<>" }, { 0x57, "F11" }, { 0x58, "F12" }, { 0x9C, "Num Enter" }, { 0x9D, "Right Ctrl" },
            { 0xB5, "Num /" }, { 0xB7, "Print Screen" }, { 0xB8, "Right Alt" }, { 0xC5, "Pause" }, { 0xC7, "Home" }, { 0xC8, "Up" },
            { 0xC9, "Page Up" }, { 0xCB, "Left" }, { 0xCD, "Right" }, { 0xCF, "End" }, { 0xD0, "Down" }, { 0xD1, "Page Down" },
            { 0xD2, "Insert" }, { 0xD3, "Delete" },
        };
        if (a_key == UnboundKey) {
            return "None";
        }
        const auto it = std::ranges::find(names, a_key, &Entry::key);
        return it != std::ranges::end(names) ? std::string(it->name) : std::format("Key {}", a_key);
    }
}
