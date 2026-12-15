#include <gtest/gtest.h>

#include <algorithm>
#include <sstream>
#include <thread>

#include <symfind/utils/Logger.h>

namespace SymFind
{

TEST(LoggerTest, WritesCompleteSeverityTaggedLinesAcrossThreads)
{
    testing::internal::CaptureStderr();
    log_message(LogLevel::Error, "opening database");
    log_message(LogLevel::Warning, "configuration changed");
    {
        std::jthread first([] { log_message(LogLevel::Debug, "first worker done"); });
        std::jthread second([] { log_message(LogLevel::Debug, "second worker done"); });
    }
    std::istringstream output(testing::internal::GetCapturedStderr());
    std::vector<std::string> lines;
    for (std::string line; std::getline(output, line);)
    {
        lines.push_back(std::move(line));
    }
    std::ranges::sort(lines);
    EXPECT_EQ(lines,
              (std::vector<std::string>{"DEBUG: first worker done",
                                        "DEBUG: second worker done",
                                        "ERROR: opening database",
                                        "WARNING: configuration changed"}));
}

} // namespace SymFind
