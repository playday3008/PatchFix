#include <cstddef>
#include <cstdint>

#include <span>
#include <type_traits>
#include <vector>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/mem/lifetime.hpp"

TEST_CASE("start_lifetime_as overloads keep the pointee's constness", "[mem]") {
    std::vector<std::byte> buf(sizeof(IMAGE_SECTION_HEADER) * 3, std::byte {});
    const auto            &cbuf = buf;

    STATIC_CHECK(std::is_same_v<decltype(mem::start_lifetime_as<IMAGE_DOS_HEADER>(buf.data())),
                                IMAGE_DOS_HEADER *>);
    STATIC_CHECK(std::is_same_v<decltype(mem::start_lifetime_as<IMAGE_DOS_HEADER>(cbuf.data())),
                                const IMAGE_DOS_HEADER *>);
    STATIC_CHECK(
        std::is_same_v<decltype(mem::start_lifetime_as<const IMAGE_DOS_HEADER>(std::uintptr_t {})),
                       const IMAGE_DOS_HEADER *>);
    STATIC_CHECK(
        std::is_same_v<decltype(mem::start_lifetime_as_array<IMAGE_SECTION_HEADER>(buf.data(), 3)),
                       std::span<IMAGE_SECTION_HEADER>>);
    STATIC_CHECK(
        std::is_same_v<decltype(mem::start_lifetime_as_array<IMAGE_SECTION_HEADER>(cbuf.data(), 3)),
                       std::span<const IMAGE_SECTION_HEADER>>);

    auto *const dos = mem::start_lifetime_as<IMAGE_DOS_HEADER>(buf.data());
    dos->e_lfanew   = 0x40;
    const auto view = mem::start_lifetime_as_array<IMAGE_SECTION_HEADER>(cbuf.data(), 3);
    CHECK(static_cast<const void *>(view.data()) == cbuf.data());
    CHECK(view.size() == 3);
    CHECK(mem::start_lifetime_as<IMAGE_DOS_HEADER>(cbuf.data())->e_lfanew == 0x40);
}
