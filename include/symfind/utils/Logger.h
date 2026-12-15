#pragma once

#include <string_view>

namespace SymFind
{

enum class LogLevel
{
    Debug,
    Warning,
    Error
};

// Keep diagnostics on stderr so stdout remains usable for search results.
void log_message(LogLevel level, std::string_view message);

} // namespace SymFind
