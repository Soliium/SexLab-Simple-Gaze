#include "Hooks.h"

#include "GazeController.h"

namespace slsg::Hooks
{
    namespace
    {
        // Vtable slot on SE and AE (Actor.h): ProcessTracking 0x122.
        constexpr std::size_t ProcessTrackingSlot = 0x122;

        std::thread::id g_mainThread;

        // A call inside Main::Update that runs every frame on the main thread. PlayerCharacter::Update isn't
        // used: the engine skips it while the player is in free camera or locked by a scene, which is
        // exactly when SexLab scenes run.
        struct MainUpdate
        {
            static void Thunk()
            {
                Original();
                if (auto* ui = RE::UI::GetSingleton(); ui && ui->GameIsPaused()) {
                    return;
                }
                GazeController::Get().Update();
            }
            static inline REL::Relocation<decltype(Thunk)> Original;
        };

        // Where the engine (and TDM) work out and push the look-at point every frame. Applying the gaze after
        // the original makes it the value the behaviour graph uses.
        template <class T>
        struct ProcessTracking
        {
            static void Thunk(T* a_this, float a_delta, RE::NiAVObject* a_obj3D)
            {
                Original(a_this, a_delta, a_obj3D);
                GazeController::Get().OnProcessTracking(a_this);
            }

            static void Install()
            {
                REL::Relocation<std::uintptr_t> vtable{ T::VTABLE[0] };
                Original = vtable.write_vfunc(ProcessTrackingSlot, Thunk);
            }

            static inline REL::Relocation<decltype(Thunk)> Original;
        };
    }

    void InstallFrameHook()
    {
        g_mainThread = std::this_thread::get_id();
        SKSE::AllocTrampoline(14);
        const REL::Relocation<std::uintptr_t> target{ RELOCATION_ID(35565, 36564), REL::VariantOffset(0x748, 0xC26, 0x7EE) };
        MainUpdate::Original = SKSE::GetTrampoline().write_call<5>(target.address(), MainUpdate::Thunk);
        logger::info("Hooks: installed on Main::Update");
    }

    void InstallTrackingHooks()
    {
        ProcessTracking<RE::Character>::Install();
        ProcessTracking<RE::PlayerCharacter>::Install();
        logger::info("Hooks: installed on Character and PlayerCharacter ProcessTracking");
    }

    bool IsMainThread()
    {
        return std::this_thread::get_id() == g_mainThread;
    }
}
