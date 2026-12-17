#include "games/tr/2013/hooks/cinematic_aspect.hpp"

#include <cstddef>
#include <cstdint>

#include <array>
#include <atomic>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/gpr.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/write.hpp"

#include "games/tr/2013/registry.hpp"
#include "games/tr/2013/structs.hpp"

namespace hooks {
    namespace {
        using Tag = games::tr::tr2013::CinematicAspectHook;

        // The cinematic camera turns its horizontal FOV into a vertical one with
        // the shell's aspect ratio. In a window the shell reports 16:9 and the
        // renderer widens the frustum to the real window, which is Hor+. In
        // exclusive fullscreen it reports the monitor's own aspect, so on an
        // ultrawide the vertical FOV shrinks and cutscenes lose their top and
        // bottom. Capping that one read at 16:9 gives the windowed result.
        constexpr float k_max_aspect = 16.0F / 9.0F;

        // PCGameShell::GetAspectRatio, taken from the vtable at the call site.
        using GetAspectRatio = games::tr::tr2013::PCGameShellVtable::GetAspectRatio;
        std::atomic<GetAspectRatio> g_original {nullptr};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
#pragma clang diagnostic pop

        // __fastcall with an unused edx matches the __thiscall call site: this in
        // ecx, no stack arguments, float returned in st(0).
        auto __fastcall clamped_aspect(games::tr::tr2013::PCGameShell *self, void *edx) -> float {
            auto aspect = g_original.load(std::memory_order_relaxed)(self, edx);
            return aspect > k_max_aspect ? k_max_aspect : aspect;
        }

        // Register holding the vtable entry at the hook, read from the load before it.
        std::uint8_t g_slot_register = 0;

        // Runs just before the call, with the vtable entry in `g_slot_register`. On GOG
        // it runs between an `fld` and its `fstp`, with the game's value live in
        // st(0), so it must not touch the x87 stack.
        struct SwapAspectCall {
            [[maybe_unused]] static constexpr std::string_view name = "CinematicAspect";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                auto &registry = games::tr::tr2013::registry();
                if (!registry.enabled<Tag>() || !registry.config<Tag>().clamp.get()) {
                    return;
                }
                auto &slot = mem::gpr(regs, g_slot_register);
                g_original.store(reinterpret_cast<GetAspectRatio>(slot), std::memory_order_relaxed);
                slot = reinterpret_cast<std::uintptr_t>(&clamped_aspect);
            }
        };
    } // namespace

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        auto addr = addrs.cinematic_aspect_call.value();

        constexpr std::size_t k_load_size = 3;
        const auto load = mem::read<std::array<std::uint8_t, k_load_size>>(addr - k_load_size);
        const auto slot = games::tr::tr2013::vtable_slot_register(load);
        if (!slot) {
            logger::get()->error("TR2013 CinematicAspectHook: no vtable load before 0x{:X}", addr);
            return false;
        }
        g_slot_register = *slot;

        auto result = mem::hook::make<SwapAspectCall>(addr);
        if (!result) {
            logger::get()->error("TR2013 CinematicAspectHook: {}", result.error());
            return false;
        }
        g_hook = std::move(*result);

        logger::get()->info("TR2013 CinematicAspectHook: installed at 0x{:X}", addr);
        return true;
    }
} // namespace hooks
