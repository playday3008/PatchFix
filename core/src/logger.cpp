#include "core/logger.hpp"

#include <cstddef>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <flat_map>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <Windows.h>

#include <spdlog/sinks/msvc_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>

namespace {
    auto null_logger() -> std::shared_ptr<spdlog::logger> {
        static const auto &inst =
            *new std::shared_ptr<spdlog::logger>([]() -> std::shared_ptr<spdlog::logger> {
                auto l = std::make_shared<spdlog::logger>("null");
                l->set_level(spdlog::level::off);
                return l;
            }());
        return inst;
    }

    auto to_display_name(std::string_view raw) -> std::string {
        std::string name(raw);
        std::ranges::replace(name, '/', '.');
        std::ranges::replace(name, '\\', '.');
        return name;
    }

    void make_logger(std::string_view                 raw_name,
                     std::vector<spdlog::sink_ptr>   &sinks,
                     std::shared_ptr<spdlog::logger> &out) {
        const std::string name = to_display_name(raw_name);
        auto created           = std::make_shared<spdlog::logger>(name, sinks.begin(), sinks.end());
        created->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%n] [%l] %v");
        created->set_level(spdlog::level::trace);
        created->flush_on(spdlog::level::info);
        spdlog::register_logger(created);
        out = std::move(created);
    }
} // namespace

struct logger::Impl {
    std::vector<spdlog::sink_ptr>                                            sinks;
    std::mutex                                                               mutex;
    std::flat_map<std::string, std::shared_ptr<spdlog::logger>, std::less<>> loggers;
};

namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
    std::unique_ptr<class logger> g_instance;
    // Keeps the crash logger alive past shutdown(), so a crash handler that loaded
    // the pointer just before it was cleared never reads a destroyed logger.
    std::shared_ptr<spdlog::logger> g_crash_owner;
#pragma clang diagnostic pop
    std::atomic<spdlog::logger *> g_crash {nullptr};
} // namespace

logger::logger(const std::filesystem::path &path, std::size_t maxSize, std::size_t maxFiles)
    : m(std::make_unique<Impl>()) {
    const spdlog::filename_t &p = path.native();
    try {
        m->sinks.push_back(
            std::make_shared<spdlog::sinks::rotating_file_sink_mt>(p, maxSize, maxFiles, true));
    } catch (const spdlog::spdlog_ex &) {
        // rotate_on_open failed: the previous process was killed and Wine
        // hasn't released the file handle yet (no FILE_SHARE_DELETE).
        // Truncate via Win32 (succeeds because the old handle allows
        // FILE_SHARE_WRITE), then open without rotation.
        auto *const h = CreateFileW(p.c_str(),
                                    GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    nullptr,
                                    TRUNCATE_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL,
                                    nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
        }
        m->sinks.push_back(
            std::make_shared<spdlog::sinks::rotating_file_sink_mt>(p, maxSize, maxFiles));
    }
    m->sinks.push_back(std::make_shared<spdlog::sinks::msvc_sink_mt>());
}

logger::~logger() {
    try {
        for (const auto [_, named] : m->loggers) {
            if (named) {
                named->flush();
            }
        }
        spdlog::shutdown();
    } catch (...) { // NOLINT(bugprone-empty-catch)
    }

    m->loggers.clear();
    m->sinks.clear();
}

void logger::init(const std::filesystem::path &path, std::size_t maxSize, std::size_t maxFiles) {
    if (g_instance) {
        return;
    }
    g_instance    = std::unique_ptr<logger>(new class logger(path, maxSize, maxFiles));
    g_crash_owner = get("crash");
    g_crash.store(g_crash_owner.get(), std::memory_order_release);
}

void logger::shutdown() {
    g_crash.store(nullptr, std::memory_order_release);
    g_instance.reset();
}

auto logger::get(std::string_view name) -> std::shared_ptr<spdlog::logger> {
    if (g_instance == nullptr) {
        return null_logger();
    }

    const std::scoped_lock<std::mutex> lock(g_instance->m->mutex);

    if (auto it = g_instance->m->loggers.find(name); it != g_instance->m->loggers.end()) {
        return it->second;
    }

    auto &slot = g_instance->m->loggers[std::string(name)];
    make_logger(name, g_instance->m->sinks, slot);
    return slot;
}

auto logger::crash() -> spdlog::logger & {
    auto *crash_log = g_crash.load(std::memory_order_acquire);
    return crash_log != nullptr ? *crash_log : *null_logger();
}
