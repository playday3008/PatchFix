#pragma once

#include <cstddef>
#include <cstdint>

#include <span>

namespace games::ac {
    // Field layout is the same in every AC game, alignment is not, so each game names its own
    // through aliases. Both are declared under pack(4) so Align alone sets alignment and size.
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

    /// The engine's `BigArray` (reflection type kind 0x18): a data pointer, a 32-bit count, then
    /// capacity and flags in one dword. 16 bytes, 8-byte aligned, in both Rogue and Syndicate
    /// (reflected size 0x10, same functions as `SmallArray`); Syndicate leaves a 4-byte gap
    /// before one that follows a `SmallArray` ending at 4 mod 8.
    ///
    /// It carries `SmallArray`'s two ownership flags with the opposite polarity: set means owned.
    /// Default construction (Rogue `sub_1407AF540`, Syndicate `sub_1422B2730`), the clear (Rogue
    /// `sub_140184F40`) and the reflection loader (Rogue `sub_140807920`) set both, and so does
    /// the reserve (Rogue `sub_1407B6BC0`) through the attach. The attach helpers (Rogue
    /// `sub_14000F270`, Syndicate `sub_1422BD270`) free the old buffer if owned and take both
    /// ownerships as booleans.
    template<typename T, std::size_t Align>
    struct alignas(Align) BigArray {
        static_assert(Align >= 4, "pack(4) already aligns the data pointer to 4");

        // NOLINTBEGIN(misc-non-private-member-variables-in-classes)
        T            *data;          ///< +0x00
        std::uint32_t count;         ///< +0x08
        std::uint32_t capacity : 29; ///< +0x0C, bits 0-28
        /// +0x0C, bit 29. Nothing in either game reads or sets it; Rogue's attach and clear keep
        /// it, Syndicate's attach clears it.
        std::uint32_t _bit29 : 1;
        /// +0x0C, bit 30. Set when the array owns its buffer; the destructors (Rogue
        /// `sub_140013ED0`, Syndicate `sub_14072F670`), the attach and the clear free it only
        /// then.
        std::uint32_t owns_buffer : 1;
        /// +0x0C, bit 31. Set when the array owns its elements; the destructors run the element
        /// destructors only then.
        std::uint32_t owns_elements : 1;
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
