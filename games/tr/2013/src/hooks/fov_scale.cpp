#include "games/tr/2013/hooks/fov_scale.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <numbers>
#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/lifetime.hpp"
#include "core/mem/write.hpp"

#include "games/tr/2013/registers.hpp"
#include "games/tr/2013/registry.hpp"
#include "games/tr/2013/structs.hpp"

namespace hooks {
    namespace {
        using Tag = games::tr::tr2013::FovScaleHook;

        // Each gameplay camera controller computes its vertical FOV in radians
        // every frame and stores it to CameraState+0xA0, which the frustum and
        // projection read. Scaling the value at those stores widens the view
        // without touching camera profile data. Cutscenes run through
        // CameraBoneCameraController, which stores the FOV to the same field
        // through an instruction this hook does not patch, so their framing is
        // unchanged. The camera shake FOV pulse is added later, on top of the
        // scaled value.
        constexpr float k_deg_to_rad = std::numbers::pi_v<float> / 180.0F;
        constexpr float k_min_fov    = 1.0F * k_deg_to_rad;
        constexpr float k_max_fov    = 160.0F * k_deg_to_rad;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_exploration_hook;
        mem::MidHook g_aim_hook;
        mem::MidHook g_force_hook;
        mem::MidHook g_anchored_hook;
#pragma clang diagnostic pop

        void scale(float &fov) {
            auto &registry = games::tr::tr2013::registry();
            if (!registry.enabled<Tag>()) {
                return;
            }
            const float multiplier = registry.config<Tag>().multiplier.get();
            if (multiplier <= 0.0F || multiplier == 1.0F) {
                return;
            }
            fov = std::clamp(fov * multiplier, k_min_fov, k_max_fov);
        }

        // Free third-person camera: exploring, climbing, traversal. FOV in xmm1.
        struct ScaleExploration {
            [[maybe_unused]] static constexpr std::string_view name = "FovScale";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                scale(regs.xmm1.f32[0]);
            }
        };

        // Aiming a weapon. FOV in xmm0.
        struct ScaleAim {
            [[maybe_unused]] static constexpr std::string_view name = "FovScale";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                scale(regs.xmm0.f32[0]);
            }
        };

        // Scripted camera that steers the view during gameplay. FOV in xmm0.
        struct ScaleForce {
            [[maybe_unused]] static constexpr std::string_view name = "FovScale";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                scale(regs.xmm0.f32[0]);
            }
        };

        // Camera anchored to a point or path in a set piece. FOV in xmm0.
        struct ScaleAnchored {
            [[maybe_unused]] static constexpr std::string_view name = "FovScale";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                scale(regs.xmm0.f32[0]);
            }
        };

        template<typename Functor>
        auto install_one(mem::MidHook &slot, std::uintptr_t addr) -> bool {
            auto result = mem::hook::make<Functor>(addr);
            if (!result) {
                logger::get()->error("TR2013 FovScaleHook: 0x{:X}: {}", addr, result.error());
                return false;
            }
            slot = std::move(*result);
            return true;
        }

        // The GOG build stores the FOV with `fstp`, so it never sits in an SSE
        // register at the store. There the hook goes on the next instruction and
        // scales the stored value in place, through the store's base register.
        std::array<std::uint8_t, 4> g_stored_base {};

        template<std::size_t Site>
        struct ScaleStored {
            [[maybe_unused]] static constexpr std::string_view name = "FovScale";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const auto camera = games::tr::tr2013::gpr(regs, std::get<Site>(g_stored_base));
                scale(mem::start_lifetime_as<games::tr::tr2013::CameraState>(camera)->vertical_fov);
            }
        };

        template<typename SseFunctor, std::size_t Site>
        auto install_site(mem::MidHook &slot, std::uintptr_t addr) -> bool {
            constexpr std::size_t k_fstp_size = 6;
            const auto            code = mem::read<std::array<std::uint8_t, k_fstp_size>>(addr);
            if (const auto base = games::tr::tr2013::x87_fov_store_base(code)) {
                std::get<Site>(g_stored_base) = *base;
                return install_one<ScaleStored<Site>>(slot, addr + k_fstp_size);
            }
            return install_one<SseFunctor>(slot, addr);
        }
    } // namespace

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        if (!install_site<ScaleExploration, 0>(g_exploration_hook,
                                               addrs.fov_exploration_store.value()) ||
            !install_site<ScaleAim, 1>(g_aim_hook, addrs.fov_aim_store.value()) ||
            !install_site<ScaleForce, 2>(g_force_hook, addrs.fov_force_store.value()) ||
            !install_site<ScaleAnchored, 3>(g_anchored_hook, addrs.fov_anchored_store.value())) {
            return false;
        }

        logger::get()->info("TR2013 FovScaleHook: installed at 0x{:X}, 0x{:X}, 0x{:X}, 0x{:X}",
                            addrs.fov_exploration_store.value(),
                            addrs.fov_aim_store.value(),
                            addrs.fov_force_store.value(),
                            addrs.fov_anchored_store.value());
        return true;
    }
} // namespace hooks
