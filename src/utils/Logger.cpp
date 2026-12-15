#include <symfind/utils/Logger.h>

#include <iostream>
#include <syncstream>

namespace SymFind
{

void log_message(LogLevel level, std::string_view message)
{
    std::string_view prefix;
    switch (level)
    {
    case LogLevel::Debug:
        prefix = "DEBUG";
        break;
    case LogLevel::Warning:
        prefix = "WARNING";
        break;
    case LogLevel::Error:
        prefix = "ERROR";
        break;
    }

    std::osyncstream(std::cerr) << prefix << ": " << message << '\n';
}

} // namespace SymFind
