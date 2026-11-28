#pragma once

#include <Windows.h>

namespace diagnostics::minidump {
    void write(EXCEPTION_POINTERS *ep);
} // namespace diagnostics::minidump
