#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <bit>
#include <iterator>
#include <string_view>
#include <vector>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/win32/pe.hpp"

namespace {
    template<typename T>
    void put(std::vector<std::uint8_t> &img, std::size_t offset, const T &value) {
        const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(value);
        std::ranges::copy(bytes, std::next(img.begin(), static_cast<std::ptrdiff_t>(offset)));
    }

    auto section(std::uint32_t rva,
                 std::uint32_t virtual_size,
                 std::uint32_t raw_ptr,
                 std::uint32_t raw_size) -> IMAGE_SECTION_HEADER {
        return {
            .Name                 = {},
            .Misc                 = {.VirtualSize = virtual_size},
            .VirtualAddress       = rva,
            .SizeOfRawData        = raw_size,
            .PointerToRawData     = raw_ptr,
            .PointerToRelocations = 0,
            .PointerToLinenumbers = 0,
            .NumberOfRelocations  = 0,
            .NumberOfLinenumbers  = 0,
            .Characteristics      = 0,
        };
    }

    // Minimal PE far enough along to exercise the section walk: the DOS and NT
    // signatures, a file header giving the section count and optional-header
    // size, and two sections.
    auto make_image() -> std::vector<std::uint8_t> {
        std::vector<std::uint8_t> img(0x3000, 0);

        constexpr std::size_t   nt                   = 0x80;
        constexpr std::uint16_t optional_header_size = 8;
        IMAGE_DOS_HEADER        dos {};
        dos.e_magic  = IMAGE_DOS_SIGNATURE;
        dos.e_lfanew = nt;
        put(img, 0, dos);
        put(img, nt, DWORD {IMAGE_NT_SIGNATURE});

        IMAGE_FILE_HEADER file {};
        file.NumberOfSections     = 2;
        file.SizeOfOptionalHeader = optional_header_size;
        put(img, nt + offsetof(IMAGE_NT_HEADERS32, FileHeader), file);

        const auto table = nt + offsetof(IMAGE_NT_HEADERS32, OptionalHeader) + optional_header_size;
        // .text: rva 0x1000 size 0x2000, raw at 0x400 size 0x2000
        put(img, table, section(0x1000, 0x2000, 0x400, 0x2000));
        // .data: rva 0x4000 virtual 0x1000 but only 0x200 on disk, raw at 0x2400
        put(img, table + sizeof(IMAGE_SECTION_HEADER), section(0x4000, 0x1000, 0x2400, 0x200));
        return img;
    }
} // namespace

TEST_CASE("rva_to_file_offset translates through the section table") {
    auto img = make_image();

    REQUIRE(win32::pe::rva_to_file_offset(img, 0x1000) == 0x400);
    REQUIRE(win32::pe::rva_to_file_offset(img, 0x1234) == 0x634);
    REQUIRE(win32::pe::rva_to_file_offset(img, 0x4000) == 0x2400);
}

TEST_CASE("rva_to_file_offset spans a section larger in memory than on disk") {
    auto img = make_image();
    // Past the 0x200 bytes of raw data but inside the 0x1000 virtual size: the
    // section still owns this RVA, so the walk must not skip past it.
    REQUIRE(win32::pe::rva_to_file_offset(img, 0x4800) == 0x2C00);
}

TEST_CASE("rva_to_file_offset rejects an offset past the end of the file") {
    auto img = make_image();
    img.resize(0x2C00);
    REQUIRE_FALSE(win32::pe::rva_to_file_offset(img, 0x4800).has_value());
}

TEST_CASE("rva_to_file_offset rejects an RVA in no section") {
    auto img = make_image();
    REQUIRE_FALSE(win32::pe::rva_to_file_offset(img, 0x500).has_value());
    REQUIRE_FALSE(win32::pe::rva_to_file_offset(img, 0x9000).has_value());
}

TEST_CASE("rva_to_file_offset refuses a truncated image") {
    const std::vector<std::uint8_t> tiny(0x20, 0);
    REQUIRE_FALSE(win32::pe::rva_to_file_offset(tiny, 0x1000).has_value());
}

TEST_CASE("rva_to_file_offset refuses an image without PE signatures") {
    auto img  = make_image();
    img.at(0) = 0;
    REQUIRE_FALSE(win32::pe::rva_to_file_offset(img, 0x1000).has_value());

    img          = make_image();
    img.at(0x80) = 0;
    REQUIRE_FALSE(win32::pe::rva_to_file_offset(img, 0x1000).has_value());
}

TEST_CASE("rva_to_file_offset refuses a section table past the end of the file") {
    auto img = make_image();
    img.resize(0xA0);
    REQUIRE_FALSE(win32::pe::rva_to_file_offset(img, 0x1000).has_value());
}

TEST_CASE("sections reads short and full-width section names") {
    // sections() reads the headers in place; vector storage is new-aligned, so
    // the NT headers at 0x80 are aligned too.
    auto img = make_image();

    constexpr std::size_t table = 0x80 + offsetof(IMAGE_NT_HEADERS32, OptionalHeader) + 8;
    constexpr std::size_t name  = offsetof(IMAGE_SECTION_HEADER, Name);
    std::ranges::copy(std::string_view {".text"}, std::next(img.begin(), table + name));
    std::ranges::copy(std::string_view {"LONGNAME"},
                      std::next(img.begin(), table + sizeof(IMAGE_SECTION_HEADER) + name));

    const auto secs = win32::pe::sections(reinterpret_cast<HMODULE>(img.data()));
    REQUIRE(secs.size() == 2);
    CHECK(secs.at(0).name == ".text");
    CHECK(secs.at(1).name == "LONGNAME");
}
