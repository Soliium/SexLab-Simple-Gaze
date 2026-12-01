#include "Input.h"

#include "Config.h"
#include "Game.h"
#include "GazeController.h"
#include "Menu.h"

namespace slsg::Input
{
    namespace
    {
        std::atomic<Bind> g_capture{ Bind::None };
        std::atomic<bool> g_refused{ false };
        std::atomic<bool> g_modifierHeld{ false };

        const Config::KeyDef& Def(Bind a_bind)
        {
            switch (a_bind) {
            case Bind::CycleActor:
                return Config::CycleActorKey;
            case Bind::CycleGaze:
                return Config::CycleGazeKey;
            case Bind::CycleEyes:
                return Config::CycleEyesKey;
            default:
                return Config::ModifierKey;
            }
        }

        // A keyboard key event (down or up), or nothing.
        const RE::ButtonEvent* KeyboardButton(const RE::InputEvent* a_event)
        {
            if (a_event->GetEventType() != RE::INPUT_EVENT_TYPE::kButton || a_event->GetDevice() != RE::INPUT_DEVICE::kKeyboard) {
                return nullptr;
            }
            const auto* button = a_event->AsButtonEvent();
            if (!button) {
                return nullptr;
            }
            const auto key = button->GetIDCode();
            return key != core::UnboundKey && key <= core::MaxKeyboardKey ? button : nullptr;
        }

        std::optional<std::uint32_t> KeyDown(const RE::InputEvent* a_event)
        {
            const auto* button = KeyboardButton(a_event);
            return button && button->IsDown() ? std::optional{ button->GetIDCode() } : std::nullopt;
        }

        // The action for a key, if it's bound to one. The modifier itself isn't an action.
        std::optional<Action> ActionFor(std::uint32_t a_key, const Settings& a_settings)
        {
            if (a_key == a_settings.cycleActorKey) {
                return Action::CycleActor;
            }
            if (a_key == a_settings.cycleGazeKey) {
                return Action::CycleHead;
            }
            if (a_key == a_settings.cycleEyesKey) {
                return Action::CycleEyes;
            }
            return std::nullopt;
        }

        class KeySink final : public RE::BSTEventSink<RE::InputEvent*>
        {
        public:
            static KeySink* Get()
            {
                static KeySink sink;
                return &sink;
            }

            RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*) override
            {
                if (!a_event) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const auto settings = Config::Get();
                if (!settings->enabled) {
                    // Modifier releases aren't seen while off; start again with it up.
                    g_modifierHeld = false;
                    return RE::BSEventNotifyControl::kContinue;
                }

                for (const auto* event = *a_event; event; event = event->next) {
                    const auto* button = KeyboardButton(event);
                    if (!button) {
                        continue;
                    }
                    const auto key = button->GetIDCode();
                    if (key == settings->modifierKey) {
                        g_modifierHeld = button->IsPressed();
                        continue;
                    }
                    // A press being captured by the settings page isn't a gameplay press.
                    if (!button->IsDown() || g_capture.load() != Bind::None) {
                        continue;
                    }
                    const auto action = ActionFor(key, *settings);
                    if (!action) {
                        continue;
                    }
                    if (settings->modifierKey != core::UnboundKey && !g_modifierHeld.load()) {
                        logger::debug("Input: key {} ignored, {} isn't held", core::KeyName(key), core::KeyName(settings->modifierKey));
                        continue;
                    }
                    // Keys typed into a menu, including the console and the settings page, aren't meant for this.
                    if (IsGameMenuOpen() || Menu::IsBlockingWindowOpen()) {
                        logger::debug("Input: key {} ignored, a menu is open", core::KeyName(key));
                        continue;
                    }
                    logger::debug("Input: key {} pressed", core::KeyName(key));
                    GazeController::Get().Request(*action);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Register()
    {
        if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
            input->AddEventSink(KeySink::Get());
            logger::info("Input: listening for keys");
        } else {
            logger::error("Input: no input device manager, keys won't work");
        }
    }

    void BeginCapture(Bind a_bind)
    {
        g_refused = false;
        g_capture = a_bind;
        logger::debug("Input: waiting for a key for {}", Def(a_bind).label);
    }

    void CancelCapture()
    {
        g_capture = Bind::None;
        g_refused = false;
    }

    Bind Capturing()
    {
        return g_capture.load();
    }

    bool CaptureRefused()
    {
        return g_refused.load();
    }

    bool OnMenuInput(RE::InputEvent* a_event)
    {
        const auto bind = g_capture.load();
        if (bind == Bind::None || !a_event) {
            return false;
        }
        if (!Menu::IsPageVisible()) {
            CancelCapture();
            return false;
        }
        const auto key = KeyDown(a_event);
        if (!key) {
            return false;
        }

        if (*key == core::EscapeKey) {
            CancelCapture();
            logger::debug("Input: capture cancelled");
            return true;
        }
        const auto settings = Config::Get();
        const auto& def = Def(bind);
        for (const auto* other : Config::AllKeys) {
            if (other != &def && *key == settings.get()->*other->member) {
                g_refused = true;
                return true;
            }
        }
        Config::Modify([&](Settings& a_change) { a_change.*def.member = *key; });
        CancelCapture();
        logger::info("Menu: {} set to {} ({})", def.label, core::KeyName(*key), *key);
        return true;
    }
}
