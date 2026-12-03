#pragma once

#include <cstddef>

#include <filesystem>
#include <span>

namespace config::detail {
    /// Whether any `FILE_NOTIFY_INFORMATION` record in `records`, as `ReadDirectoryChangesW` writes
    /// them, names `file_name`. The comparison is `std::filesystem::path` equality, which is
    /// case-sensitive. Records are followed through `NextEntryOffset` until one is zero or the next
    /// header would not fit. Every record is bounds-checked against `records`, and a truncated
    /// record or an exception while comparing or logging the name yields `false`.
    ///
    /// `records` must start on a `DWORD` boundary and every `NextEntryOffset` must be a multiple of
    /// 4, as `ReadDirectoryChangesW` guarantees; the headers are read in place.
    [[nodiscard]] auto records_name_file(std::span<const std::byte>   records,
                                         const std::filesystem::path &file_name) -> bool;
} // namespace config::detail
