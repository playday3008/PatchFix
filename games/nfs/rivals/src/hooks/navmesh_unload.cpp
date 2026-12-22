#include "games/nfs/rivals/hooks/navmesh_unload.hpp"

#include <cstdint>

#include <bit>
#include <string_view>
#include <utility>

#include <Windows.h>

#include "core/logger.hpp"

#include "core/mem/hook.hpp"
#include "core/mem/lifetime.hpp"

#include "games/nfs/rivals/registry.hpp"
#include "games/nfs/rivals/structs.hpp"

namespace games::nfs::rivals {
    namespace {
        /// `bfx::RemoveResource(handle)` on the default space: removes a completed resource or
        /// cancels a pending add, under NavPower's lock.
        using RemoveResourceFn = void (*)(std::uintptr_t handle);

        RemoveResourceFn g_remove_resource = nullptr;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_hook;
#pragma clang diagnostic pop

        template<typename T>
        auto addr(const T *object) -> std::uintptr_t {
            return std::bit_cast<std::uintptr_t>(object);
        }

        auto tracing() -> bool {
            auto &reg = registry();
            return reg.enabled<TraceHook>() && reg.config<TraceHook>().trace.get();
        }

        // In the navmesh manager's unregister, on unload, after the entry for the navmesh was
        // found and before it is queued for removal; entry in rbx.
        struct Unregister {
            [[maybe_unused]] static constexpr std::string_view name = "NavMeshUnload";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (!registry().enabled<NavMeshUnloadHook>()) {
                    return;
                }
                auto                &entry  = *mem::start_lifetime_as<fb::NavMeshEntry>(regs.rbx);
                const std::uintptr_t handle = addr(&entry.Handle);
                if (tracing()) {
                    // The handle points at NavPower's record of the resource, whose flags hold
                    // its state in bits 24-27 and its reference count below.
                    const fb::NavPowerRecord *const record = entry.Handle;
                    const auto                      flags  = record != nullptr ? record->Flags : 0;
                    logger::get()->info(
                        "[Trace] navmesh unload entry={:#x} record={:#x} state={} refs={} tid={}",
                        regs.rbx,
                        addr(record),
                        (flags >> 24U) & 0xFU,
                        flags & 0xFFFFFFU,
                        GetCurrentThreadId());
                }
                g_remove_resource(handle);
            }
        };
    } // namespace
} // namespace games::nfs::rivals

namespace hooks {
    auto HookTraits<games::nfs::rivals::NavMeshUnloadHook>::install(const Addrs &addrs) -> bool {
        namespace nr = games::nfs::rivals;
        nr::g_remove_resource =
            reinterpret_cast<nr::RemoveResourceFn>(addrs.navpower_remove_resource.value());
        const auto addr   = addrs.navmesh_unregister_queue.value();
        auto       result = mem::hook::make<nr::Unregister>(addr);
        if (!result) {
            logger::get()->error("NFSRivals NavMeshUnloadHook: {}", result.error());
            return false;
        }
        nr::g_hook = std::move(*result);

        logger::get()->info(
            "NFSRivals NavMeshUnloadHook: installed at 0x{:X} (RemoveResource 0x{:X})",
            addr,
            addrs.navpower_remove_resource.value());
        return true;
    }
} // namespace hooks
