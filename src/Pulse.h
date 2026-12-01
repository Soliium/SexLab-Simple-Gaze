#pragma once

// The selection pulse: a short white tint that fades in and out over an actor's whole body.
// Every function here runs on the main thread.
namespace slsg::Pulse
{
    // Starts a pulse on a_actor, ending any pulse still running.
    void Start(RE::Actor* a_actor);

    // Fades the running pulse; removes it once it's over. Once per frame.
    void Update();

    // Removes the tint at once.
    void Stop();
}
