#pragma once

#include <cstdlib>
#include <iostream>
#include <tuple>

#include <symfind/core/Symbol.h>
#include <symfind/elf/ElfParser.h>
#include <symfind/filesystem/FSScanner.h>
#include <symfind/utils/Global.h>
#include <symfind/utils/NoCopy.h>
#include <symfind/utils/NoMove.h>
#include <symfind/utils/Threading.h>

// NOLINTBEGIN(cppcoreguidelines-special-member-functions,readability-identifier-length,readability-redundant-access-specifiers)

namespace SymFind
{

using IgnoreSymbolCallback = std::function<bool(const SymFind::SymbolEntry &)>;

class SymFinder : NoCopy, NoMove
{
public:
    explicit SymFinder(ConfigParserPtr conf, const FSScanner &fsscanner, IgnoreSymbolCallback ignore_symbol,
                       Demangling demangling = Demangling::Enabled, bool verbose = false) noexcept;

private:
    ConfigParserPtr _conf;
    const FSScanner &_fsscanner;
};

} // namespace SymFind

// NOLINTEND(cppcoreguidelines-special-member-functions,readability-identifier-length,readability-redundant-access-specifiers)
