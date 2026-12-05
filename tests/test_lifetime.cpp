#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <bit>
#include <iterator>
#include <ranges>
#include <span>
#include <type_traits>
#include <vector>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/mem/lifetime.hpp"

namespace {
    template<typename T>
    void put(std::vector<std::byte> &buf, std::size_t offset, const T &value) {
        const auto bytes = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
        std::ranges::copy(bytes, std::next(buf.begin(), static_cast<std::ptrdiff_t>(offset)));
    }

    template<typename T>
    auto copy_out(const std::vector<std::byte> &buf, std::size_t offset) -> T {
        std::array<std::byte, sizeof(T)> bytes {};
        std::ranges::copy_n(std::next(buf.begin(), static_cast<std::ptrdiff_t>(offset)),
                            sizeof(T),
                            bytes.begin());
        return std::bit_cast<T>(bytes);
    }

    auto section(std::uint32_t rva, std::uint32_t raw_size) -> IMAGE_SECTION_HEADER {
        IMAGE_SECTION_HEADER header {};
        header.VirtualAddress = rva;
        header.SizeOfRawData  = raw_size;
        return header;
    }
} // namespace

TEST_CASE("start_lifetime_as views PE headers as their bytes", "[mem]") {
    // vector storage is new-aligned, so the NT headers at 0x80 are aligned too.
    constexpr std::size_t  nt = 0x80;
    std::vector<std::byte> img(0x200, std::byte {});

    IMAGE_DOS_HEADER dos {};
    dos.e_magic  = IMAGE_DOS_SIGNATURE;
    dos.e_lfanew = nt;
    put(img, 0, dos);

    IMAGE_NT_HEADERS headers {};
    headers.Signature                   = IMAGE_NT_SIGNATURE;
    headers.FileHeader.NumberOfSections = 3;
    headers.FileHeader.TimeDateStamp    = 0x1234'5678;
    put(img, nt, headers);

    const auto       &image = img;
    const auto *const view  = mem::start_lifetime_as<IMAGE_DOS_HEADER>(image.data());
    STATIC_CHECK(std::is_same_v<decltype(mem::start_lifetime_as<IMAGE_DOS_HEADER>(image.data())),
                                const IMAGE_DOS_HEADER *>);
    CHECK(static_cast<const void *>(view) == image.data());
    const auto dos_copy = copy_out<IMAGE_DOS_HEADER>(img, 0);
    CHECK(view->e_magic == dos_copy.e_magic);
    CHECK(view->e_lfanew == dos_copy.e_lfanew);

    const auto        base    = reinterpret_cast<std::uintptr_t>(image.data());
    const auto *const nt_view = mem::start_lifetime_as<const IMAGE_NT_HEADERS>(base + nt);
    const auto        nt_copy = copy_out<IMAGE_NT_HEADERS>(img, nt);
    STATIC_CHECK(std::is_same_v<decltype(mem::start_lifetime_as<const IMAGE_NT_HEADERS>(base + nt)),
                                const IMAGE_NT_HEADERS *>);
    CHECK(nt_view->Signature == nt_copy.Signature);
    CHECK(nt_view->FileHeader.NumberOfSections == nt_copy.FileHeader.NumberOfSections);
    CHECK(nt_view->FileHeader.TimeDateStamp == nt_copy.FileHeader.TimeDateStamp);

    auto *const mutable_view = mem::start_lifetime_as<IMAGE_DOS_HEADER>(img.data());
    mutable_view->e_lfanew   = 0x40;
    CHECK(copy_out<IMAGE_DOS_HEADER>(img, 0).e_lfanew == 0x40);
}

TEST_CASE("start_lifetime_as_array views contiguous records", "[mem]") {
    const auto             expected = std::to_array<IMAGE_SECTION_HEADER>({
        section(0x1000, 0x200),
        section(0x2000, 0x400),
        section(0x3000, 0x600),
    });
    std::vector<std::byte> buf(sizeof(expected), std::byte {});
    put(buf, 0, expected);

    const auto &cbuf = buf;
    const auto  view = mem::start_lifetime_as_array<IMAGE_SECTION_HEADER>(cbuf.data(), 3);
    STATIC_CHECK(std::is_same_v<decltype(view), const std::span<const IMAGE_SECTION_HEADER>>);
    REQUIRE(view.size() == expected.size());
    CHECK(static_cast<const void *>(view.data()) == cbuf.data());
    for (const auto [got, want] : std::views::zip(view, expected)) {
        CHECK(got.VirtualAddress == want.VirtualAddress);
        CHECK(got.SizeOfRawData == want.SizeOfRawData);
    }

    const auto writable = mem::start_lifetime_as_array<IMAGE_SECTION_HEADER>(buf.data(), 3);
    STATIC_CHECK(std::is_same_v<decltype(writable), const std::span<IMAGE_SECTION_HEADER>>);
    writable[1].SizeOfRawData = 0x800;
    CHECK(copy_out<std::array<IMAGE_SECTION_HEADER, 3>>(buf, 0)[1].SizeOfRawData == 0x800);

    CHECK(mem::start_lifetime_as_array<IMAGE_SECTION_HEADER>(buf.data(), 0).empty());
}
