#pragma once

#include "core/hooks/registry/registry.hpp"

#include "games/tr/2013/hooks/achievement_sync.hpp"
#include "games/tr/2013/hooks/camera_shake.hpp"
#include "games/tr/2013/hooks/cinematic_aspect.hpp"
#include "games/tr/2013/hooks/fov_scale.hpp"
#include "games/tr/2013/hooks/frame_limiter.hpp"
#include "games/tr/2013/hooks/movie_relayout.hpp"
#include "games/tr/2013/hooks/multiplayer_mouse.hpp"
#include "games/tr/2013/hooks/save_compatibility.hpp"
#include "games/tr/2013/hooks/voice_language.hpp"

namespace games::tr::tr2013 {
    /// Every Tomb Raider (2013) hook, in the order the registry holds them.
    using AllHooks = hooks::hook_list<MovieRelayoutHook,
                                      CameraShakeHook,
                                      CinematicAspectHook,
                                      VoiceLanguageHook,
                                      FovScaleHook,
                                      FrameLimiterHook,
                                      SaveCompatibilityHook,
                                      MultiplayerMouseHook,
                                      AchievementSyncHook>;

    /// Registry type for the Tomb Raider (2013) plugin.
    using TR2013Registry = hooks::Registry<AllHooks>;

    /// The plugin's single registry instance, created on first use.
    auto registry() -> TR2013Registry &;
} // namespace games::tr::tr2013
