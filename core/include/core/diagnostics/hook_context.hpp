#pragma once

#include <string_view>

namespace diagnostics::hook_context {
    void set_name(std::string_view name);
    auto name() -> std::string_view;
} // namespace diagnostics::hook_context
