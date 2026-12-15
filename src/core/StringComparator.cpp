#include <symfind/core/StringComparator.h>

#include <regex>
#include <string_view>

#include <re2/re2.h>

#include <rapidfuzz/fuzz.hpp>

namespace SymFind
{

// -----------------------------------------------------------------------------
// Free Functions
// -----------------------------------------------------------------------------

namespace
{

RE2::Options regex_options(Re2RegexStringComparator::Input input)
{
    RE2::Options options;
    options.set_literal(input == Re2RegexStringComparator::Input::Literal);
    options.set_log_errors(false);
    return options;
}

} // namespace

// -----------------------------------------------------------------------------
// Default String Comparator Implementation
// -----------------------------------------------------------------------------

DefaultStringComparator::DefaultStringComparator(const std::string &fixed_str) noexcept : _fixed_str(fixed_str)
{
}

bool DefaultStringComparator::operator()(const std::string_view &str_to_compare) const noexcept
{
    return _fixed_str == str_to_compare;
}

// -----------------------------------------------------------------------------
// STD Regex String Comparator Implementation
// -----------------------------------------------------------------------------

StdRegexStringComparator::StdRegexStringComparator(const std::string &fixed_str) noexcept
{
    try
    {
        _regexp.emplace(fixed_str, std::regex::optimize);
    }
    catch (const std::regex_error &)
    {
    }
}

bool StdRegexStringComparator::operator()(const std::string_view &str_to_compare) const noexcept
{
    try
    {
        return _regexp && std::regex_search(str_to_compare.begin(), str_to_compare.end(), *_regexp);
    }
    catch (const std::regex_error &)
    {
        return false;
    }
}

// -----------------------------------------------------------------------------
// Re2 Regex String Comparator Implementation
// -----------------------------------------------------------------------------

Re2RegexStringComparator::Re2RegexStringComparator(const std::string &fixed_str, Input input) noexcept
    : _regexp(fixed_str, regex_options(input))
{
}

bool Re2RegexStringComparator::operator()(const std::string_view &str_to_compare) const noexcept
{
    return RE2::PartialMatch(str_to_compare, _regexp);
}

bool Re2RegexStringComparator::is_valid() const noexcept
{
    return _regexp.ok();
}

// -----------------------------------------------------------------------------
// Fuzzy String Comparator Implementation
// -----------------------------------------------------------------------------

FuzzyStringComparator::FuzzyStringComparator(const std::string &fixed_str, double threshold)
    : _scorer(fixed_str), _threshold(threshold)
{
}

bool FuzzyStringComparator::operator()(const std::string_view &str_to_compare) const noexcept
{
    return _scorer.similarity(str_to_compare) >= _threshold;
}

} // namespace SymFind
