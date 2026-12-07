#include <cstddef>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include <Windows.h>

#include <catch2/catch_test_macros.hpp>

#include "core/config/notify_records.hpp"

namespace {
    constexpr std::wstring_view k_ours = L"PatchFix.ini";

    // Lays records out as ReadDirectoryChangesW does: each one starts on a DWORD boundary and
    // the previous record's NextEntryOffset points at it. Vector storage comes from operator
    // new, so the first record is suitably aligned too.
    struct Records {
        std::vector<std::byte>     bytes;
        std::optional<std::size_t> last;

        // Appends a record naming `name` and returns its offset.
        auto add(std::wstring_view name) -> std::size_t {
            const std::size_t at         = bytes.size();
            const std::size_t name_bytes = name.size() * sizeof(WCHAR);
            const std::size_t end        = offsetof(FILE_NOTIFY_INFORMATION, FileName) + name_bytes;
            bytes.resize(at +
                         std::max(sizeof(FILE_NOTIFY_INFORMATION), (end + 3) & ~std::size_t {3}));

            put(at + offsetof(FILE_NOTIFY_INFORMATION, Action), FILE_ACTION_MODIFIED);
            put(at + offsetof(FILE_NOTIFY_INFORMATION, FileNameLength),
                static_cast<DWORD>(name_bytes));
            std::ranges::copy(
                std::as_bytes(std::span(name)),
                std::span(bytes).subspan(at + offsetof(FILE_NOTIFY_INFORMATION, FileName)).begin());
            if (last) {
                set_next(*last, static_cast<DWORD>(at - *last));
            }
            last = at;
            return at;
        }

        void set_next(std::size_t record, DWORD value) {
            put(record + offsetof(FILE_NOTIFY_INFORMATION, NextEntryOffset), value);
        }

        void set_action(std::size_t record, DWORD value) {
            put(record + offsetof(FILE_NOTIFY_INFORMATION, Action), value);
        }

        void set_name_length(std::size_t record, DWORD value) {
            put(record + offsetof(FILE_NOTIFY_INFORMATION, FileNameLength), value);
        }

        void put(std::size_t at, DWORD value) {
            std::ranges::copy(std::as_bytes(std::span(&value, 1)),
                              std::span(bytes).subspan(at).begin());
        }

        [[nodiscard]] auto span() const -> std::span<const std::byte> { return bytes; }
    };

    auto names_ours(std::span<const std::byte> records) -> bool {
        return config::detail::records_name_file(records, std::filesystem::path(k_ours));
    }
} // namespace

TEST_CASE("records_name_file matches a single record naming the file", "[config][watcher]") {
    Records r;
    r.add(L"PatchFix.ini");
    CHECK(names_ours(r.span()));
}

TEST_CASE("records_name_file rejects a single record naming another file", "[config][watcher]") {
    Records r;
    r.add(L"other.ini");
    CHECK_FALSE(names_ours(r.span()));
}

TEST_CASE("records_name_file compares the whole name, not a prefix", "[config][watcher]") {
    Records r;
    r.add(L"PatchFix.ini.bak");
    r.add(L"PatchFix.in");
    CHECK_FALSE(names_ours(r.span()));
}

TEST_CASE("records_name_file follows NextEntryOffset to later records", "[config][watcher]") {
    Records r;
    r.add(L"a.txt");
    r.add(L"longer name that pads the record.log");
    r.add(L"PatchFix.ini");
    CHECK(names_ours(r.span()));
}

TEST_CASE("records_name_file rejects a chain where no record names the file", "[config][watcher]") {
    Records r;
    r.add(L"a.txt");
    r.add(L"b.txt");
    r.add(L"c.txt");
    CHECK_FALSE(names_ours(r.span()));
}

TEST_CASE("records_name_file stops at a zero NextEntryOffset", "[config][watcher]") {
    Records    r;
    const auto first = r.add(L"a.txt");
    r.add(L"PatchFix.ini");
    r.set_next(first, 0);
    CHECK_FALSE(names_ours(r.span()));
}

TEST_CASE("records_name_file stops when NextEntryOffset points past the buffer",
          "[config][watcher]") {
    Records    r;
    const auto first = r.add(L"a.txt");
    r.add(L"PatchFix.ini");
    r.set_next(first, static_cast<DWORD>(r.bytes.size()));
    CHECK_FALSE(names_ours(r.span()));
}

TEST_CASE("records_name_file stops when the next header would not fit", "[config][watcher]") {
    Records r;
    r.add(L"a.txt");
    const auto second = r.add(L"PatchFix.ini");
    CHECK_FALSE(names_ours(r.span().first(second + sizeof(FILE_NOTIFY_INFORMATION) - 1)));
}

TEST_CASE("records_name_file rejects a record whose FileNameLength runs past the buffer",
          "[config][watcher]") {
    Records    r;
    const auto record = r.add(L"PatchFix.ini");
    r.set_name_length(record, 4096);
    CHECK_FALSE(names_ours(r.span()));
}

TEST_CASE("records_name_file rejects a buffer cut inside the name", "[config][watcher]") {
    Records r;
    r.add(L"PatchFix.ini");
    const std::size_t name_end =
        offsetof(FILE_NOTIFY_INFORMATION, FileName) + (k_ours.size() * sizeof(WCHAR));
    CHECK(names_ours(r.span().first(name_end)));
    CHECK_FALSE(names_ours(r.span().first(name_end - 1)));
}

TEST_CASE("records_name_file gives up at a truncated record before a match", "[config][watcher]") {
    Records    r;
    const auto first = r.add(L"a.txt");
    r.add(L"PatchFix.ini");
    r.set_name_length(first, 4096);
    CHECK_FALSE(names_ours(r.span()));
}

TEST_CASE("records_name_file rejects buffers too short for a header", "[config][watcher]") {
    Records r;
    r.add(L"PatchFix.ini");
    CHECK_FALSE(names_ours({}));
    CHECK_FALSE(names_ours(r.span().first(sizeof(FILE_NOTIFY_INFORMATION) - 1)));
}

TEST_CASE("records_name_file ignores trailing bytes after the last record", "[config][watcher]") {
    Records r;
    r.add(L"PatchFix.ini");
    r.bytes.resize(r.bytes.size() + 3, std::byte {0xCC});
    CHECK(names_ours(r.span()));
}

TEST_CASE("records_name_file ignores case, as Windows file names do", "[config][watcher]") {
    Records r;
    r.add(L"patchfix.INI");
    CHECK(names_ours(r.span()));
}

TEST_CASE("records_name_file stops at a NextEntryOffset that would wrap the offset",
          "[config][watcher]") {
    Records    r;
    const auto first = r.add(L"a.txt");
    r.add(L"PatchFix.ini");
    r.set_next(first, 0xFFFF'FFFC);
    CHECK_FALSE(names_ours(r.span()));
}

TEST_CASE("records_name_file matches a non-ASCII file name", "[config][watcher]") {
    Records r;
    r.add(L"a.txt");
    r.add(L"Тест テスト.ini");
    CHECK(config::detail::records_name_file(r.span(), L"Тест テスト.ini"));
    CHECK_FALSE(config::detail::records_name_file(r.span(), L"Тест.ini"));
}

TEST_CASE("records_name_file matches the file renamed into place", "[config][watcher]") {
    Records    r;
    const auto old_name = r.add(L"PatchFix.ini.tmp");
    const auto new_name = r.add(L"PatchFix.ini");
    r.set_action(old_name, FILE_ACTION_RENAMED_OLD_NAME);
    r.set_action(new_name, FILE_ACTION_RENAMED_NEW_NAME);
    CHECK(names_ours(r.span()));
}

TEST_CASE("records_name_file ignores the file being deleted", "[config][watcher]") {
    Records    r;
    const auto removed = r.add(L"PatchFix.ini");
    r.set_action(removed, FILE_ACTION_REMOVED);
    CHECK_FALSE(names_ours(r.span()));
}

TEST_CASE("records_name_file ignores the file being renamed away", "[config][watcher]") {
    Records    r;
    const auto old_name = r.add(L"PatchFix.ini");
    const auto new_name = r.add(L"PatchFix.ini.bak");
    r.set_action(old_name, FILE_ACTION_RENAMED_OLD_NAME);
    r.set_action(new_name, FILE_ACTION_RENAMED_NEW_NAME);
    CHECK_FALSE(names_ours(r.span()));
}

TEST_CASE("records_name_file matches the file added back", "[config][watcher]") {
    Records    r;
    const auto removed = r.add(L"PatchFix.ini");
    const auto added   = r.add(L"PatchFix.ini");
    r.set_action(removed, FILE_ACTION_REMOVED);
    r.set_action(added, FILE_ACTION_ADDED);
    CHECK(names_ours(r.span()));
}
