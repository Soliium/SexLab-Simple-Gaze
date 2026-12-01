#pragma once

namespace slsg::Input
{
    enum class Bind
    {
        None,
        CycleActor,
        CycleGaze,
        CycleEyes,
        Modifier
    };

    // Registers the gameplay key handler. Input is only observed, never consumed. Call on kDataLoaded.
    void Register();

    // Key capture for the menu: the next keyboard press becomes the bind, Esc cancels.
    void BeginCapture(Bind a_bind);
    void CancelCapture();
    [[nodiscard]] Bind Capturing();
    // The last press during this capture was another bind's key, so it was refused.
    [[nodiscard]] bool CaptureRefused();

    // SKSE Menu Framework input callback. Returns true to swallow the press it captured.
    bool OnMenuInput(RE::InputEvent* a_event);
}
