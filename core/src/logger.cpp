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
#include <spdlog/spdlog.h>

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
        spdlog::register_logger(created);
        out = std::move(created);
    }

    // Formats through spdlog and writes each line straight to the file, unbuffered, so lines
    // that crash handlers append in between stay in order.
    class FileSink final : public spdlog::sinks::base_sink<std::mutex> {
      public:
        explicit FileSink(logging::RotatingFile &file) : m_file(&file) {}

      protected:
        void sink_it_(const spdlog::details::log_msg &msg) override {
            spdlog::memory_buf_t formatted;
            formatter_->format(msg, formatted);
            m_file->write({formatted.data(), formatted.size()});
        }

        void flush_() override {}

      private:
        logging::RotatingFile *m_file;
    };
} // namespace

struct logger::Impl {
    std::vector<spdlog::sink_ptr>                                            sinks;
    std::mutex                                                               mutex;
    std::flat_map<std::string, std::shared_ptr<spdlog::logger>, std::less<>> loggers;
};

namespace {
    // Allocated once and never freed: a crash handler may append through it at any time, even
    // after shutdown() or during process exit, and a closed file ignores the write.
    auto log_file() -> logging::RotatingFile & {
        static auto &file = *new logging::RotatingFile;
        return file;
    }

    // Leaked like the log file, so no destructor takes the sink and registry locks at process
    // exit, when DllMain skips shutdown() because terminated threads may hold them.
    auto instance() -> std::unique_ptr<class logger> & {
        static auto &inst = *new std::unique_ptr<class logger>;
        return inst;
    }

    // The log file once init() has opened it. The crash path reads this instead of calling
    // log_file(), whose first call takes the static-initialization lock.
    std::atomic<logging::RotatingFile *> g_crash_file {nullptr};
} // namespace

logger::logger(logging::RotatingFile &file) : m(std::make_unique<Impl>()) {
    m->sinks.push_back(std::make_shared<FileSink>(file));
    m->sinks.push_back(std::make_shared<spdlog::sinks::msvc_sink_mt>());
}

logger::~logger() {
    try {
        spdlog::shutdown();
    } catch (...) { // NOLINT(bugprone-empty-catch)
    }

    m->loggers.clear();
    m->sinks.clear();
}

void logger::init(const std::filesystem::path &path, std::size_t maxSize, std::size_t maxFiles) {
    if (instance()) {
        return;
    }
    auto &file = log_file();
    file.open(path, maxSize, maxFiles);
    instance() = std::unique_ptr<logger>(new class logger(file));
    g_crash_file.store(&file, std::memory_order_release);
}

void logger::shutdown() {
    instance().reset();
    if (auto *const file = g_crash_file.load(std::memory_order_acquire)) {
        file->close();
    }
}

auto logger::get(std::string_view name) -> std::shared_ptr<spdlog::logger> {
    const auto &inst = instance();
    if (inst == nullptr) {
        return null_logger();
    }

    const std::scoped_lock<std::mutex> lock(inst->m->mutex);

    if (const auto it = inst->m->loggers.find(name); it != inst->m->loggers.end()) {
        return it->second;
    }

    auto &slot = inst->m->loggers[std::string(name)];
    make_logger(name, inst->m->sinks, slot);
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
