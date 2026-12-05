#include <array>
#include <span>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "core/util/format.hpp"

TEST_CASE("format_into returns the written prefix when the text fits", "[format_into]") {
    std::array<char, 16> buf {};
    const auto           text = util::format_into(buf, "{}-{:02X}", "ab", 10);

    CHECK(std::string {text} == "ab-0A");
    CHECK(text.data() == buf.data());
}

TEST_CASE("format_into fills the buffer exactly when the text has its length", "[format_into]") {
    std::array<char, 5> buf {};
    const auto          text = util::format_into(buf, "{}-{}", 12, 34);

    CHECK(text.size() == buf.size());
    CHECK(std::string {text} == "12-34");
}

TEST_CASE("format_into cuts longer text at the end of the buffer", "[format_into]") {
    std::array<char, 8> buf {};
    buf.fill('#');
    const auto text = util::format_into(std::span {buf}.first(4), "{}", 123456);

    CHECK(std::string {text} == "1234");
    CHECK(text.data() == buf.data());
    CHECK(buf[4] == '#');

    CHECK(util::format_into(std::span<char> {}, "{}", 1).empty());
}

TEST_CASE("format_into formats wide text and leaves the rest of the buffer", "[format_into]") {
    std::array<wchar_t, 16> buf {};
    buf.fill(L'#');
    const auto text = util::format_into(buf, L"{}.{:02}", L"x", 7);

    CHECK(std::wstring {text} == L"x.07");
    CHECK(text.data() == buf.data());
    CHECK(buf.at(text.size()) == L'#');
}
