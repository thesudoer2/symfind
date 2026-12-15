#pragma once

#include <optional>
#include <regex>
#include <string_view>

#include <cstdint>
#include <type_traits>

#include <re2/re2.h>

#include <rapidfuzz/fuzz.hpp>

#include <symfind/utils/Global.h>
#include <symfind/utils/NoCopy.h>
#include <symfind/utils/NoMove.h>

namespace SymFind
{

enum StringComparatorType : std::uint8_t
{
    StringComparatorType_NOT_SET = 0x00,
    StringComparatorType_DEFAULT = 0x01,
    StringComparatorType_REGEX = 0x02,
    StringComparatorType_FUZZY = 0x04,
    StringComparatorType_UNKNOWN = 0x08,
};

class StringComparator : NoCopy, NoMove
{
public:
    virtual ~StringComparator() = default;

    virtual bool operator()(const std::string_view &str_to_compare) const noexcept = 0;
};

class DefaultStringComparator final : public StringComparator
{
public:
    explicit DefaultStringComparator(const std::string &fixed_str) noexcept;

    bool operator()(const std::string_view &str_to_compare) const noexcept override;

private:
    std::string _fixed_str;
};

class StdRegexStringComparator final : public StringComparator
{
public:
    explicit StdRegexStringComparator(const std::string &fixed_str) noexcept;

    bool operator()(const std::string_view &str_to_compare) const noexcept override;

private:
    std::optional<std::regex> _regexp;
};

class Re2RegexStringComparator final : public StringComparator
{
public:
    enum class Input { Literal, Pattern };

    explicit Re2RegexStringComparator(const std::string &fixed_str, Input input = Input::Literal) noexcept;

    bool operator()(const std::string_view &str_to_compare) const noexcept override;
    [[nodiscard]] bool is_valid() const noexcept;

private:
    RE2 _regexp;
};

class FuzzyStringComparator : public StringComparator
{
public:
    explicit FuzzyStringComparator(const std::string &fixed_str, double threshold = 80.0);

    bool operator()(const std::string_view &str_to_compare) const noexcept override;

private:
    rapidfuzz::fuzz::CachedRatio<std::string::value_type> _scorer;
    double _threshold;
};

using StringComparatorPtr = std::unique_ptr<StringComparator>;

template <typename... Args>
StringComparatorPtr make_string_comparator(StringComparatorType comp_type, Args &&...args) noexcept
{
    switch (comp_type)
    {
    case StringComparatorType_DEFAULT:
        if constexpr (std::is_constructible_v<DefaultStringComparator, Args...>)
        {
            return std::make_unique<DefaultStringComparator>(std::forward<Args>(args)...);
        }
        return nullptr;

    case StringComparatorType_REGEX:
        if constexpr (std::is_constructible_v<Re2RegexStringComparator, Args...>)
        {
            return std::make_unique<Re2RegexStringComparator>(std::forward<Args>(args)...);
        }
        return nullptr;

    case StringComparatorType_FUZZY:
        if constexpr (std::is_constructible_v<FuzzyStringComparator, Args...>)
        {
            return std::make_unique<FuzzyStringComparator>(std::forward<Args>(args)...);
        }
        return nullptr;

    default:
        return nullptr;
    }
}

} // namespace SymFind
