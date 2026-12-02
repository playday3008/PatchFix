#include "games/ac/rogue/hooks/language_unlock.hpp"

#include <cstdint>

#include <string_view>
#include <utility>

#include "core/logger.hpp"

#include "core/mem/call.hpp"
#include "core/mem/hook.hpp"
#include "core/mem/insn.hpp"
#include "core/mem/write.hpp"

#include "games/ac/rogue/language.hpp"
#include "games/ac/rogue/registry.hpp"
#include "games/ac/rogue/structs.hpp"

namespace hooks {
    using games::ac::rogue::Language;
    using games::ac::rogue::LanguageAvailability;
    using games::ac::rogue::LocalizationManager;
    using games::ac::rogue::k_all_menu;
    using games::ac::rogue::k_all_audio;

    namespace {
        using Tag = games::ac::rogue::LanguageUnlockHook;

        enum class GameId : std::uint16_t {
            uplay_ww   = 0x37FU,
            steam_ww   = 0x3A6U,
            uplay_ru   = 0x4A2U,
            steam_ru   = 0x4A3U,
            uplay_asia = 0x67DU,
            steam_asia = 0x67EU,
        };

        std::uintptr_t        s_is_steam_addr    = 0;
        std::uintptr_t        s_set_audio_lang   = 0;
        LanguageAvailability *s_ui_languages     = nullptr;
        LanguageAvailability *s_audio_languages  = nullptr;
        std::uint32_t        *s_lang_idx_global  = nullptr;
        std::uint32_t        *s_ui_lang_global   = nullptr;
        Language              s_ui_language      = Language::None;
        GameId                s_real_game_id     = GameId::uplay_ww;
        LocalizationManager **s_loc_mgr_ptr      = nullptr;
        std::uintptr_t        s_reload_lang_fn   = 0;
        Language              s_current_language = Language::None;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
        mem::MidHook g_lang_bf_hook;
        mem::MidHook g_game_id_hook;
#pragma clang diagnostic pop

        struct LangBitfieldPatch {
            [[maybe_unused]] static constexpr std::string_view name = "LanguageUnlock/Bitfield";

            /// Replays the erased `mov ecx, ebx` and `call SetAudioLanguage`.
            [[maybe_unused]] static void replay(mem::Registers &regs) {
                regs.rcx = static_cast<std::uint32_t>(regs.rbx);
                mem::invoke<void(std::uint32_t)>(s_set_audio_lang,
                                                 static_cast<std::uint32_t>(regs.rcx));
            }

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                replay(regs);

                const auto orig = s_ui_languages->available;

                const bool is_steam = mem::invoke<std::uint8_t()>(s_is_steam_addr) != 0;

                if (util::bitfield::has(orig, Language::Russian)) {
                    s_real_game_id = is_steam ? GameId::steam_ru : GameId::uplay_ru;
                } else if (util::bitfield::has(orig, Language::Korean) &&
                           util::bitfield::has(orig, Language::ChineseTrad)) {
                    s_real_game_id = is_steam ? GameId::steam_asia : GameId::uplay_asia;
                } else {
                    s_real_game_id = is_steam ? GameId::steam_ww : GameId::uplay_ww;
                }

                s_ui_languages->available    = k_all_menu;
                s_audio_languages->available = k_all_audio;

                if (s_ui_language != Language::None) {
                    if (s_lang_idx_global != nullptr) {
                        *s_lang_idx_global = std::to_underlying(s_ui_language);
                    }
                    if (s_ui_lang_global != nullptr) {
                        *s_ui_lang_global = std::to_underlying(s_ui_language);
                    }
                }
            }
        };

        struct GetGameIdGuard {
            [[maybe_unused]] static constexpr std::string_view name = "LanguageUnlock/GameId";

            [[maybe_unused]] static void operator()(mem::Registers &regs) {
                regs.rax = std::to_underlying(s_real_game_id);
            }
        };
    } // namespace

    void HookTraits<games::ac::rogue::LanguageUnlockHook>::on_reload(const Config &cfg) {
        auto new_lang = cfg.ui_language.get();
        if (new_lang == s_current_language) {
            return;
        }

        if (new_lang == Language::None) {
            logger::get()->warn(
                "LanguageUnlockHook: cannot revert to default language at runtime, restart required");
            return;
        }

        auto idx = std::to_underlying(new_lang);
        if (s_ui_lang_global != nullptr) {
            *s_ui_lang_global = idx;
        }
        if (s_lang_idx_global != nullptr) {
            *s_lang_idx_global = idx;
        }

        if (s_loc_mgr_ptr != nullptr && s_reload_lang_fn != 0) {
            auto *loc_mgr = *s_loc_mgr_ptr;
            if (loc_mgr != nullptr) {
                mem::invoke<void(LocalizationManager *, unsigned, int, int)>(s_reload_lang_fn,
                                                                             loc_mgr,
                                                                             0U,
                                                                             static_cast<int>(idx),
                                                                             0);
                mem::invoke<void(LocalizationManager *, unsigned, int, int)>(s_reload_lang_fn,
                                                                             loc_mgr,
                                                                             2U,
                                                                             static_cast<int>(idx),
                                                                             0);
                logger::get()->info("LanguageUnlockHook: reloaded UI strings for language {}", idx);
            }
        }

        s_current_language = new_lang;
        logger::get()->info("LanguageUnlockHook: runtime language switched to {}", idx);
    }

    auto HookTraits<games::ac::rogue::LanguageUnlockHook>::install(const Addrs &addrs) -> bool {
        logger::get()->trace("LanguageUnlockHook: installing");

        const auto &cfg        = games::ac::rogue::registry().config<Tag>();
        const bool  unlock_all = cfg.unlock_all.get();
        s_ui_language          = cfg.ui_language.get();

        if (!unlock_all && s_ui_language == Language::None) {
            logger::get()->info("LanguageUnlockHook: nothing enabled, skipping");
            return true;
        }

        if (s_ui_language != Language::None) {
            if (addrs.get_language.has_value()) {
                s_lang_idx_global = reinterpret_cast<std::uint32_t *>(
                    mem::insn::read_rel(addrs.get_language.value() + 6));
                *s_lang_idx_global = std::to_underlying(s_ui_language);
                logger::get()->trace("LanguageUnlockHook: lang_idx=0x{:X} override={}",
                                     reinterpret_cast<std::uintptr_t>(s_lang_idx_global),
                                     std::to_underlying(s_ui_language));
            } else {
                logger::get()->warn(
                    "LanguageUnlockHook: UILanguage set but GET_LANGUAGE pattern failed");
            }

            // g_uiLanguage is the actual runtime language state read by GetLanguage().
            // g_languageIndex (above) is only copied into g_uiLanguage once during GameInit,
            // so we must write g_uiLanguage directly to survive InitLanguageFromFile's
            // validation pass that reads GetLanguage() after our hook fires.
            auto get_lang_fn = mem::insn::branch_target(addrs.lang_setup.value() + 7);
            if (get_lang_fn) {
                s_ui_lang_global =
                    reinterpret_cast<std::uint32_t *>(mem::insn::read_rel(*get_lang_fn + 2));
                *s_ui_lang_global = std::to_underlying(s_ui_language);
                logger::get()->trace("LanguageUnlockHook: ui_lang=0x{:X}",
                                     reinterpret_cast<std::uintptr_t>(s_ui_lang_global));
            } else {
                logger::get()->warn(
                    "LanguageUnlockHook: failed to resolve GetLanguage from lang_setup");
            }

            if (addrs.loc_init.has_value()) {
                auto loc_init = addrs.loc_init.value();
                s_loc_mgr_ptr =
                    reinterpret_cast<LocalizationManager **>(mem::insn::read_rel(loc_init + 0x0C));
                auto reload_opt = mem::insn::branch_target(loc_init + 0x20);
                if (reload_opt) {
                    s_reload_lang_fn = *reload_opt;
                    logger::get()->trace("LanguageUnlockHook: loc_mgr_ptr=0x{:X} reload_fn=0x{:X}",
                                         reinterpret_cast<std::uintptr_t>(s_loc_mgr_ptr),
                                         s_reload_lang_fn);
                } else {
                    logger::get()->warn(
                        "LanguageUnlockHook: failed to resolve reload_fn from LOC_INIT");
                    s_loc_mgr_ptr = nullptr;
                }
            } else {
                logger::get()->info(
                    "LanguageUnlockHook: LOC_INIT pattern not found, runtime switching unavailable");
            }

            s_current_language = s_ui_language;
        }

        if (!unlock_all) {
            logger::get()->info("LanguageUnlockHook: UILanguage only (UnlockAll=false)");
            return true;
        }

        auto get_game_id   = addrs.get_game_id.value();
        auto lang_bf_write = addrs.lang_bf_write.value();
        auto lang_setup    = addrs.lang_setup.value();

        auto is_steam_opt = mem::insn::branch_target(get_game_id + 0x12);
        if (!is_steam_opt) {
            logger::get()->error("LanguageUnlockHook: failed to resolve IsSteam branch target");
            return false;
        }
        s_is_steam_addr = *is_steam_opt;

        auto set_audio_opt = mem::insn::branch_target(lang_setup + 2);
        if (!set_audio_opt) {
            logger::get()->error("LanguageUnlockHook: failed to resolve SetAudioLanguage target");
            return false;
        }
        s_set_audio_lang = *set_audio_opt;

        // The first two stores write the `available` mask, at offset 0, of each global.
        s_ui_languages =
            reinterpret_cast<LanguageAvailability *>(mem::insn::read_rel(lang_bf_write + 2));
        s_audio_languages =
            reinterpret_cast<LanguageAvailability *>(mem::insn::read_rel(lang_bf_write + 8));

        // Pre-patch bitfields before game main calls GetLanguage/SetGameLanguage.
        // The lang file loader may overwrite these later — the callback re-patches.
        s_ui_languages->available    = k_all_menu;
        s_audio_languages->available = k_all_audio;

        logger::get()->trace("LanguageUnlockHook: IsSteam=0x{:X}", s_is_steam_addr);
        logger::get()->trace("LanguageUnlockHook: ui_languages=0x{:X} audio_languages=0x{:X}",
                             reinterpret_cast<std::uintptr_t>(s_ui_languages),
                             reinterpret_cast<std::uintptr_t>(s_audio_languages));

        if (auto h = mem::hook::make<LangBitfieldPatch>(lang_setup, lang_setup + 7)) {
            g_lang_bf_hook = std::move(*h);
        } else {
            logger::get()->error("LanguageUnlockHook: lang_bf hook failed: {}", h.error());
            return false;
        }

        constexpr std::uintptr_t get_game_id_nop_size = 9;
        constexpr std::uintptr_t get_game_id_jmp_size = 5;
        if (!mem::nop(get_game_id, get_game_id_nop_size)) {
            logger::get()->error("LanguageUnlockHook: failed to nop get_game_id");
            return false;
        }
        if (auto h = mem::hook::make<GetGameIdGuard>(get_game_id)) {
            g_game_id_hook = std::move(*h);
        } else {
            logger::get()->error("LanguageUnlockHook: game_id hook failed: {}", h.error());
            return false;
        }
        if (!mem::ret(get_game_id + get_game_id_jmp_size)) {
            logger::get()->error("LanguageUnlockHook: failed to write ret after get_game_id hook");
            return false;
        }

        logger::get()->trace("LanguageUnlockHook: installed");
        return true;
    }
} // namespace hooks
