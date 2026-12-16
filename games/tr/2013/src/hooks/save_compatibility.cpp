#include "games/tr/2013/hooks/save_compatibility.hpp"

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <new>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "core/logger.hpp"

#include "core/mem/gpr.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/lifetime.hpp"
#include "core/mem/write.hpp"

#include "games/tr/2013/registry.hpp"
#include "games/tr/2013/structs.hpp"

namespace hooks {
    namespace {
        using Tag = games::tr::tr2013::SaveCompatibilityHook;

        // Every build writes each save as one zlib stream holding the same game
        // state. The Steam build (Steam Cloud) and the GOG build (the same code
        // over GOG's Steam API layer) store the 40-byte slot info (date,
        // progress) a second time after the game state and fill the load menu
        // from that trailer. The Epic build (local files) writes the game state
        // only and reads the slot info from its first 40 bytes, which usually
        // match the trailer.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_cloud_hook;
        mem::MidHook g_local_hook;
#pragma clang diagnostic pop

        // Steam and GOG builds: a save without slot info (an Epic save) inflates 40
        // bytes short, so the trailing slot info is read from memory the inflate
        // never wrote. It is filled from the start of the game state instead.

        // Argument `index` of a cdecl call that just returned, still on the stack at `esp`.
        auto stack_arg(std::uintptr_t esp, std::size_t index) -> std::uintptr_t {
            return mem::read<std::uintptr_t>(esp + (index * sizeof(std::uintptr_t)));
        }

        // Register holding the cloud thread's request at the hook, read from the
        // load after it: edi on Steam, esi on GOG.
        std::uint8_t g_request_register = 0;

        // Runs right after the inflate call in the cloud thread's read path, with
        // its result in eax and its cdecl arguments still on the stack: the
        // inflated buffer, sized for the game state plus the slot info, at [esp],
        // and a pointer to the inflated size at [esp+4]. Both builds' uncompress
        // only read their argument slots, so these still hold what was passed.
        struct FillSlotInfo {
            [[maybe_unused]] static constexpr std::string_view name = "SaveCompatibility/Cloud";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                if (regs.eax != 0 || !games::tr::tr2013::registry().enabled<Tag>()) {
                    return;
                }
                const auto &request =
                    *mem::start_lifetime_as<const games::tr::tr2013::CloudSaveRequest>(
                        mem::gpr(regs, g_request_register));
                const auto state_size     = request.state_size;
                const auto slot_info_size = request.slot_info_size;
                const auto inflated_size  = mem::read<std::uint32_t>(stack_arg(regs.esp, 1));
                if (!games::tr::tr2013::cloud_needs_slot_info(state_size,
                                                              slot_info_size,
                                                              inflated_size)) {
                    return;
                }
                // Backward so the copy stays correct even if the slot info were
                // ever larger than the game state and the ranges overlapped.
                const auto buffer =
                    mem::span_at(stack_arg(regs.esp, 0), state_size + slot_info_size);
                std::ranges::copy_backward(buffer.first(slot_info_size), buffer.end());
                logger::get()->info(
                    "TR2013 SaveCompatibilityHook: filled slot info of a save without it");
            }
        };

        // Epic build: saves are inflated into a buffer of exactly the game
        // state's size, so a Steam save fills it and zlib returns Z_BUF_ERROR
        // before it reaches the stream's checksum. To accept such a save without
        // skipping that check, it is inflated again into a buffer with room for
        // the slot info, and taken only if that succeeds, checksum included, at
        // exactly the Steam size. The trailing slot info is dropped.

        // The hook sits right after a 5-byte call to the game's zlib uncompress.
        constexpr std::uintptr_t k_call_size = 5;

        // zlib uncompress(dest, &dest_len, src, src_len), statically linked.
        using Uncompress        = int(__cdecl *)(void          *dest,
                                                 std::uint32_t *dest_len,
                                                 const void    *src,
                                                 std::uint32_t  src_len);
        Uncompress g_uncompress = nullptr;

        // Runs right after the inflate call in the local-save worker, with its
        // result in eax and its four arguments still on the stack. On failure
        // uncompress leaves *dest_len at the buffer size.
        struct AcceptTrailingSlotInfo {
            [[maybe_unused]] static constexpr std::string_view name = "SaveCompatibility/Local";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                const auto z_result = static_cast<int>(regs.eax);
                if (z_result != games::tr::tr2013::k_z_buf_error ||
                    !games::tr::tr2013::registry().enabled<Tag>()) {
                    return;
                }
                const auto  dest      = stack_arg(regs.esp, 0);
                auto       *dest_len  = reinterpret_cast<std::uint32_t *>(stack_arg(regs.esp, 1));
                const auto *src       = reinterpret_cast<const void *>(stack_arg(regs.esp, 2));
                const auto  src_len   = static_cast<std::uint32_t>(stack_arg(regs.esp, 3));
                const auto  dest_size = *dest_len;

                const auto scratch_size = dest_size + games::tr::tr2013::k_slot_info_size;
                // An exception cannot unwind through the hook stub, so a failed
                // allocation is caught here and leaves the stock rejection.
                std::vector<std::byte> scratch;
                try {
                    scratch.resize(scratch_size);
                } catch (const std::bad_alloc &) {
                    logger::get()->warn(
                        "TR2013 SaveCompatibilityHook: out of memory, save rejected");
                    return;
                }
                auto       scratch_len = scratch_size;
                const auto result      = g_uncompress(scratch.data(), &scratch_len, src, src_len);
                if (!games::tr::tr2013::accept_reinflated(result, scratch_len, dest_size)) {
                    logger::get()->warn(
                        "TR2013 SaveCompatibilityHook: save rejected (zlib {}, {} bytes)",
                        result,
                        scratch_len);
                    return;
                }
                std::ranges::copy(std::span {scratch}.first(dest_size),
                                  mem::span_at(dest, dest_size).begin());
                *dest_len = dest_size;
                regs.eax  = 0;
                logger::get()->info(
                    "TR2013 SaveCompatibilityHook: loaded a save with trailing slot info");
            }
        };
    } // namespace

    auto HookTraits<Tag>::install(const Addrs &addrs) -> bool {
        if (!addrs.cloud_inflate_result && !addrs.save_inflate_result) {
            logger::get()->error("TR2013 SaveCompatibilityHook: no save read path found");
            return false;
        }

        if (addrs.cloud_inflate_result) {
            auto addr = addrs.cloud_inflate_result.value();

            // `add esp, 10h; test eax, eax; jnz` before the request's slot load.
            constexpr std::size_t k_slot_load_offset = 7;
            constexpr std::size_t k_slot_load_size   = 3;
            const auto            slot_load =
                mem::read<std::array<std::uint8_t, k_slot_load_size>>(addr + k_slot_load_offset);
            const auto request = games::tr::tr2013::cloud_request_register(slot_load);
            if (!request) {
                logger::get()->error("TR2013 SaveCompatibilityHook: no request load after 0x{:X}",
                                     addr);
                return false;
            }
            g_request_register = *request;

            auto result = mem::hook::make<FillSlotInfo>(addr);
            if (!result) {
                logger::get()->error("TR2013 SaveCompatibilityHook: {}", result.error());
                return false;
            }
            g_cloud_hook = std::move(*result);
            logger::get()->info("TR2013 SaveCompatibilityHook: cloud read at 0x{:X}", addr);
        }

        // A failure past this point unhooks the cloud half, so a hook reported
        // as failed does not keep running.
        if (addrs.save_inflate_result) {
            auto addr       = addrs.save_inflate_result.value();
            auto uncompress = mem::insn::branch_target(addr - k_call_size);
            if (!uncompress) {
                logger::get()->error("TR2013 SaveCompatibilityHook: expected a call before 0x{:X}",
                                     addr);
                g_cloud_hook = {};
                return false;
            }
            g_uncompress = reinterpret_cast<Uncompress>(*uncompress);

            auto result = mem::hook::make<AcceptTrailingSlotInfo>(addr);
            if (!result) {
                logger::get()->error("TR2013 SaveCompatibilityHook: {}", result.error());
                g_cloud_hook = {};
                return false;
            }
            g_local_hook = std::move(*result);
            logger::get()->info("TR2013 SaveCompatibilityHook: local save read at 0x{:X}", addr);
        }
        return true;
    }
} // namespace hooks
