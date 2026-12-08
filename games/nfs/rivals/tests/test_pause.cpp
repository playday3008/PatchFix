#include <catch2/catch_test_macros.hpp>

#include "games/nfs/rivals/hooks/pause.hpp"

using games::nfs::rivals::mix_group_plays_while_paused;
using games::nfs::rivals::pause_skips_updater;

TEST_CASE("pause skips the updaters that move the world", "[nfs-rivals][pause]") {
    CHECK(pause_skips_updater("ClientVehicleLodSystemEntity"));
    CHECK(pause_skips_updater("ClientRaceSoundEntity"));
    CHECK(pause_skips_updater("ClientTimeOfDayManagerEntity"));
    CHECK(pause_skips_updater("ClientParticipantMap"));
    CHECK(pause_skips_updater("Effect"));
}

TEST_CASE("pause keeps the menu's updaters running", "[nfs-rivals][pause]") {
    CHECK_FALSE(pause_skips_updater("ClientUIEntityManagerEntity"));
    CHECK_FALSE(pause_skips_updater("ClientInputTriggerEntity"));
    CHECK_FALSE(pause_skips_updater("DelayEntity"));
    CHECK_FALSE(pause_skips_updater("StopWatchEntity"));
    CHECK_FALSE(pause_skips_updater("TimelineEntityUpdater"));
    CHECK_FALSE(pause_skips_updater(""));
}

TEST_CASE("pause matches updater names exactly", "[nfs-rivals][pause]") {
    CHECK_FALSE(pause_skips_updater("StopWatchEntityX"));
    CHECK_FALSE(pause_skips_updater("stopwatchentity"));
}

TEST_CASE("UI and music mix groups keep playing while paused", "[nfs-rivals][pause]") {
    CHECK(mix_group_plays_while_paused("UI"));
    CHECK(mix_group_plays_while_paused("UIMenus"));
    CHECK(mix_group_plays_while_paused("Mixer/Groups/UI_Frontend"));
    CHECK(mix_group_plays_while_paused("FrontEnd"));
    CHECK(mix_group_plays_while_paused("PauseMenu"));
    CHECK(mix_group_plays_while_paused("Music"));
    CHECK(mix_group_plays_while_paused("LicensedMusic"));
    CHECK(mix_group_plays_while_paused("hud_sfx"));
}

TEST_CASE("gameplay mix groups pause", "[nfs-rivals][pause]") {
    CHECK_FALSE(mix_group_plays_while_paused("Vehicles"));
    CHECK_FALSE(mix_group_plays_while_paused("TireSkids"));
    CHECK_FALSE(mix_group_plays_while_paused("Quiet"));
    CHECK_FALSE(mix_group_plays_while_paused("Building"));
    CHECK_FALSE(mix_group_plays_while_paused("Ambience"));
    CHECK_FALSE(mix_group_plays_while_paused(""));
}
