#include <limits>
#include <optional>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/hooks/settings_override.hpp"

using Catch::Approx;
using games::nfs::rivals::catch_up_ticks;
using games::nfs::rivals::frame_cap_value;
using games::nfs::rivals::TrackedSetting;
using games::nfs::rivals::vsync_value;
using games::nfs::rivals::VSyncMode;

TEST_CASE("frame_cap_value passes caps of 1 and above through", "[nfs-rivals]") {
    CHECK(frame_cap_value(144.0F) == 144.0F);
    CHECK(frame_cap_value(1.0F) == 1.0F);
}

TEST_CASE("frame_cap_value turns caps below 1 into uncapped", "[nfs-rivals]") {
    CHECK(frame_cap_value(0.5F) == 0.0F);
    CHECK(frame_cap_value(0.0F) == 0.0F);
    CHECK(frame_cap_value(-5.0F) == 0.0F);
}

TEST_CASE("frame_cap_value never passes NaN or infinity to the engine", "[nfs-rivals]") {
    CHECK(frame_cap_value(std::numeric_limits<float>::quiet_NaN()) == 0.0F);
    CHECK(frame_cap_value(-std::numeric_limits<float>::infinity()) == 0.0F);
}

TEST_CASE("VSync INI values parse case-insensitively", "[nfs-rivals]") {
    const hooks::default_parser<VSyncMode> parse;
    CHECK(parse("game") == VSyncMode::Game);
    CHECK(parse("ON") == VSyncMode::On);
    CHECK(parse("off") == VSyncMode::Off);
    CHECK(parse("2") == VSyncMode::Off);
}

TEST_CASE("Unknown VSync INI values leave VSync to the game", "[nfs-rivals]") {
    const hooks::default_parser<VSyncMode> parse;
    CHECK(parse("maybe") == VSyncMode::Game);
    CHECK(parse("") == VSyncMode::Game);
    CHECK(parse("7") == VSyncMode::Game);
}

TEST_CASE("vsync_value overrides only when forced", "[nfs-rivals]") {
    CHECK_FALSE(vsync_value(VSyncMode::Game).has_value());
    CHECK(vsync_value(VSyncMode::On) == true);
    CHECK(vsync_value(VSyncMode::Off) == false);
}

TEST_CASE("TrackedSetting puts the game value back after an override", "[nfs-rivals]") {
    TrackedSetting<float> setting;
    float                 field = 200.0F;
    setting.apply(field, 144.0F);
    CHECK(field == 144.0F);
    setting.apply(field, std::nullopt);
    CHECK(field == 200.0F);
}

TEST_CASE("TrackedSetting keeps the game value when Lua leaves the field alone", "[nfs-rivals]") {
    TrackedSetting<float> setting;
    float                 field = 200.0F;
    setting.apply(field, 144.0F);
    setting.observe(field);
    setting.apply(field, std::nullopt);
    CHECK(field == 200.0F);
}

TEST_CASE("TrackedSetting adopts a game value written over the override", "[nfs-rivals]") {
    TrackedSetting<float> setting;
    float                 field = 200.0F;
    setting.apply(field, 144.0F);
    field = 60.0F;
    setting.apply(field, 144.0F);
    CHECK(field == 144.0F);
    setting.apply(field, std::nullopt);
    CHECK(field == 60.0F);
}

TEST_CASE("TrackedSetting leaves a field it never wrote alone", "[nfs-rivals]") {
    TrackedSetting<bool> setting;
    bool                 field = true;
    setting.apply(field, std::nullopt);
    CHECK(field);
}

TEST_CASE("tick_length follows the simulation rate", "[nfs-rivals]") {
    CHECK(games::nfs::rivals::tick_length(30) == Approx(1.0F / 30.0F));
    CHECK(games::nfs::rivals::tick_length(60) == Approx(1.0F / 60.0F));
}

TEST_CASE("tick_length falls back to 30 Hz for rates the engine cannot run", "[nfs-rivals]") {
    CHECK(games::nfs::rivals::tick_length(0) == Approx(1.0F / 30.0F));
    CHECK(games::nfs::rivals::tick_length(100000) == Approx(1.0F / 30.0F));
}

TEST_CASE("catch_up_ticks keeps full speed down to 15 FPS", "[nfs-rivals]") {
    CHECK(catch_up_ticks(60) == 4);
    CHECK(catch_up_ticks(50) == 4);
    CHECK(catch_up_ticks(120) == 8);
    CHECK(catch_up_ticks(20) == 2);
    CHECK(catch_up_ticks(1) == 1);
}

TEST_CASE("catch_up_ticks treats an unusable rate as 30 Hz", "[nfs-rivals]") {
    CHECK(catch_up_ticks(0) == 2);
    CHECK(catch_up_ticks(100000) == 2);
}

TEST_CASE("TrackedSetting keeps a game value equal to the one the plugin wrote", "[nfs-rivals]") {
    TrackedSetting<float> setting;
    float                 field = 200.0F;
    setting.apply(field, 144.0F);
    // The game applies its settings: the field first goes back to the game's own value, then the
    // game writes 144, which is also what the plugin held.
    setting.release(field);
    CHECK(field == 200.0F);
    field = 144.0F;
    setting.observe(field);
    setting.apply(field, std::nullopt);
    CHECK(field == 144.0F);
}

TEST_CASE("TrackedSetting release leaves a field it does not hold alone", "[nfs-rivals]") {
    TrackedSetting<bool> setting;
    bool                 field = true;
    setting.release(field);
    CHECK(field);
}

TEST_CASE("TrackedSetting records a game write equal to the value it holds", "[nfs-rivals]") {
    TrackedSetting<bool> setting;
    bool                 field = true;
    setting.apply(field, false);
    // The player turns the setting off while the plugin holds it off: the write changes nothing
    // in the field, but is the game's.
    setting.record(false);
    field = false;
    setting.apply(field, false);
    CHECK(setting.game() == false);
    setting.apply(field, std::nullopt);
    CHECK_FALSE(field);
}

TEST_CASE("TrackedSetting keeps a recorded value until the game writes the field", "[nfs-rivals]") {
    TrackedSetting<bool> setting;
    bool                 field = false;
    setting.apply(field, false);
    // Recorded before the game's own write reaches the field.
    setting.record(true);
    setting.apply(field, false);
    CHECK(setting.game() == true);
    field = true;
    setting.apply(field, false);
    CHECK_FALSE(field);
    setting.apply(field, std::nullopt);
    CHECK(field);
}
