// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#pragma once

#include <cstdlib>
#include <string_view>

namespace Core::HLE {

/// Enables verbose HOME handoff diagnostics when explicitly requested by the user.
inline bool IsHomeHandoffTraceEnabled() {
    static const bool enabled = [] {
        const char* value = std::getenv("AZAHAR_YW_QA_HOME_HANDOFF_TRACE");
        return value && std::string_view{value} == "1";
    }();
    return enabled;
}

} // namespace Core::HLE
