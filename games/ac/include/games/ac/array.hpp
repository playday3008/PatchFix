#pragma once

#include <cstddef>
#include <cstdint>

#include <span>

namespace games::ac {
    // Field layout is the same in every AC game, alignment is not, so each game names its own
    // through aliases. Declared under pack(4) so Align alone sets alignment and size.
#pragma pack(push, 4)
    /// The engine's `SmallArray` (reflection type kind 0x1D): a data pointer, then capacity and
    /// two flags in one word, then a 16-bit count.
    /// - Rogue: 16 bytes, 8-byte aligned (reflected size 0x10, `sub_1408131E0`).
    /// - Syndicate: 12 bytes, 4-byte aligned (reflected size 0xC, `sub_1422F5650`); it embeds one
    ///   at +0x22C in a device slot and at +0x79C in the device manager.
    ///
    /// The flags mark what the array does not own. Arrays over inline or fixed storage borrow the
    /// buffer; borrowed views and static tables borrow both. Default construction leaves both
    /// clear, and the reserve (Rogue `sub_1407B6A50`) and the reflection loader (Rogue
    /// `sub_140807920`) clear both after they allocate. The attach helpers (Rogue
    /// `sub_140003200`, Syndicate `sub_1422BD330`) free the old buffer if owned and take both
    /// ownerships as booleans.
    ///
    /// The game reads capacity and flags as one dword and masks the capacity with 0x3FFF (Rogue
    /// `sub_1406F0880`, `sub_1405C23B0`).
    template<typename T, std::size_t Align>
    struct alignas(Align) SmallArray {
        static_assert(Align >= 4, "pack(4) already aligns the data pointer to 4");

        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        T            *data;          ///< +0x00
        std::uint16_t capacity : 14; ///< +0x08, bits 0-13
        /// +0x08, bit 14. Set when the array does not own its elements; the destructors (Rogue
        /// `sub_140006360`, Syndicate `sub_140010770`) skip the element destructors.
        std::uint16_t borrows_elements : 1;
        /// +0x08, bit 15. Set when the array does not own its buffer; the destructors, the
        /// reserve and the attach skip the free, and Rogue's swap (`sub_1403DDF70`) copies
        /// instead of stealing.
        std::uint16_t borrows_buffer : 1;
        std::uint16_t count; ///< +0x0A
        // NOLINTEND(misc-non-private-member-variables-in-classes)

        /// The `count` live elements; empty when `data` is null.
        [[nodiscard]] auto span() const -> std::span<T> {
            if (data == nullptr) {
                return {};
            }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
            return {data, count};
#pragma clang diagnostic pop
        }
    };
#pragma pack(pop)
} // namespace games::ac
