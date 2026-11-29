#pragma once

#include <string_view>

namespace diagnostics::hook_context {
    /// Sets the hook name for the current thread, which patch registration and crash reports use as
    /// the label; an empty view clears it. Only the view is stored, so `name` must outlive its use.
    void set_name(std::string_view name);

    /// The current thread's hook name, or an empty view when none is set.
    auto name() -> std::string_view;
} // namespace diagnostics::hook_context
