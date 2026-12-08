#include <cstdint>

#include <string>

#include <catch2/catch_test_macros.hpp>

#include "games/ac/syndicate/hooks/prompt_override.hpp"

using Type   = games::ac::syndicate::DeviceSlot::Type;
using Parser = hooks::default_parser<Type>;

namespace {
    auto parse(const std::string &s) -> Type {
        return Parser {}(s);
    }
} // namespace

TEST_CASE("PromptType accepts every enum name", "[syndicate][prompt]") {
    CHECK(parse("KeyboardMouse") == Type::KeyboardMouse);
    CHECK(parse("DirectInput") == Type::DirectInput);
    CHECK(parse("XInput") == Type::XInput);
    CHECK(parse("DirectInputPad") == Type::DirectInputPad);
    CHECK(parse("DualShock3") == Type::DualShock3);
    CHECK(parse("DualShock4") == Type::DualShock4);
}

TEST_CASE("PromptType keeps the old Xbox and PlayStation names", "[syndicate][prompt]") {
    CHECK(parse("Xbox") == Type::XInput);
    CHECK(parse("PlayStation") == Type::DualShock4);
}

TEST_CASE("PromptType names ignore case", "[syndicate][prompt]") {
    CHECK(parse("xinput") == Type::XInput);
    CHECK(parse("XINPUT") == Type::XInput);
    CHECK(parse("dualshock3") == Type::DualShock3);
    CHECK(parse("keyboardmouse") == Type::KeyboardMouse);
    CHECK(parse("XBOX") == Type::XInput);
    CHECK(parse("playstation") == Type::DualShock4);
}

TEST_CASE("PromptType accepts the integers 0 to 5", "[syndicate][prompt]") {
    CHECK(parse("0") == Type::KeyboardMouse);
    CHECK(parse("1") == Type::DirectInput);
    CHECK(parse("2") == Type::XInput);
    CHECK(parse("3") == Type::DirectInputPad);
    CHECK(parse("4") == Type::DualShock3);
    CHECK(parse("5") == Type::DualShock4);
    CHECK(parse(" 2 ") == Type::XInput);
}

TEST_CASE("PromptType falls back to DualShock4 on bad input", "[syndicate][prompt]") {
    CHECK(parse("6") == Type::DualShock4);
    CHECK(parse("-1") == Type::DualShock4);
    CHECK(parse("100") == Type::DualShock4);
    CHECK(parse("") == Type::DualShock4);
    CHECK(parse("Gamepad") == Type::DualShock4);
    CHECK(parse("2x") == Type::DualShock4);
    CHECK(parse("XInput2") == Type::DualShock4);
}
