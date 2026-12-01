#pragma once

#include "Config.h"

namespace slsg
{
    // Shows a top-left corner message, if bNotifications is on. Main thread only.
    inline void Notify(const std::string& a_text)
    {
        logger::debug("Notify: {}", a_text);
        if (Config::Get()->notifications) {
            RE::SendHUDMessage::ShowHUDMessage(a_text.c_str(), nullptr, true);
        }
    }

    // A game menu has taken over, such as the journal or console.
    [[nodiscard]] inline bool IsGameMenuOpen()
    {
        auto* ui = RE::UI::GetSingleton();
        return ui && (ui->GameIsPaused() || ui->IsModalMenuOpen() || ui->IsApplicationMenuOpen());
    }
}
