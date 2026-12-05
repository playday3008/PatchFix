#include "core/logger.hpp"

#include <cstddef>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <flat_map>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <Windows.h>

#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/msvc_sink.h>

#include "core/logging/rotating_file.hpp"
#include "core/util/format.hpp"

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

    // Formats through spdlog and writes each line straight to the file, unbuffered, so lines
    // that crash handlers append in between stay in order.
    class FileSink final : public spdlog::sinks::base_sink<std::mutex> {
      public:
        explicit FileSink(std::shared_ptr<logging::RotatingFile> file) : m_file(std::move(file)) {}

      protected:
        void sink_it_(const spdlog::details::log_msg &msg) override {
            spdlog::memory_buf_t formatted;
            formatter_->format(msg, formatted);
            m_file->write({formatted.data(), formatted.size()});
        }

        void flush_() override {}

      private:
        std::shared_ptr<logging::RotatingFile> m_file;
    };
} // namespace

struct logger::Impl {
    std::shared_ptr<logging::RotatingFile>                                   file;
    std::vector<spdlog::sink_ptr>                                            sinks;
    std::mutex                                                               mutex;
    std::flat_map<std::string, std::shared_ptr<spdlog::logger>, std::less<>> loggers;
};

namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
    std::unique_ptr<class logger> g_instance;
    // Keeps the log file object alive past shutdown(), so a crash handler that loaded the pointer
    // just before it was cleared never reads a destroyed object.
    std::shared_ptr<logging::RotatingFile> g_file_owner;
#pragma clang diagnostic pop
    std::atomic<logging::RotatingFile *> g_crash_file {nullptr};
} // namespace

logger::logger(const std::filesystem::path &path, std::size_t maxSize, std::size_t maxFiles)
    : m(std::make_unique<Impl>()) {
    m->file = std::make_shared<logging::RotatingFile>(path, maxSize, maxFiles);
    m->sinks.push_back(std::make_shared<FileSink>(m->file));
    m->sinks.push_back(std::make_shared<spdlog::sinks::msvc_sink_mt>());
}

logger::~logger() {
    // At process exit DllMain skips shutdown(), so this destructor is what runs. The vectored
    // handler stays registered and may still report a fault after the file object below is gone.
    g_crash_file.store(nullptr, std::memory_order_release);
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
    g_instance   = std::unique_ptr<logger>(new class logger(path, maxSize, maxFiles));
    g_file_owner = g_instance->m->file;
    g_crash_file.store(g_file_owner.get(), std::memory_order_release);
}

void logger::shutdown() {
    g_crash_file.store(nullptr, std::memory_order_release);
    g_instance.reset();
    if (g_file_owner) {
        g_file_owner->close();
    }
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

auto logger::crash() -> CrashLog {
    return {};
}

auto logger::CrashLog::format_prefix(std::span<char, k_line_size> line,
                                     spdlog::level::level_enum    level) -> std::size_t {
    SYSTEMTIME now {};
    GetLocalTime(&now);
    // Matches the pattern make_logger() sets; test_crash_line.cpp checks that they agree.
    return util::format_into(line.first<k_text_size>(),
                             "[{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03}] [crash] [{}] ",
                             now.wYear,
                             now.wMonth,
                             now.wDay,
                             now.wHour,
                             now.wMinute,
                             now.wSecond,
                             now.wMilliseconds,
                             spdlog::level::to_string_view(level))
        .size();
}

void logger::CrashLog::emit(std::span<char, k_line_size> line, std::size_t length) {
    auto *const file = g_crash_file.load(std::memory_order_acquire);
    if (file == nullptr) {
        return;
    }

    constexpr std::string_view eol {SPDLOG_EOL};
    std::ranges::copy(eol, line.subspan(length).begin());
    file->append({line.data(), length + eol.size()});
}
