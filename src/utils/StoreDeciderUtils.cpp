#include <symfind/utils/StoreDeciderUtils.h>

#include <symfind/core/StringComparator.h>
#include <symfind/core/Symbol.h>

namespace SymFind
{

bool matches_definition(const SymbolMetaData &metadata, SymbolDefinitionToPrint visibility) noexcept
{
    return visibility == SymbolDefinitionToPrint_SHOWFULL ||
           (metadata.is_defined ? visibility == SymbolDefinitionToPrint_ONLYDEFINED
                                : visibility == SymbolDefinitionToPrint_ONLYRUNTIME);
}

bool symfinder_symbol_should_be_stored(const SymbolEntry &entry,
                                      SymbolDefinitionToPrint visibility,
                                      const StringComparator &compare_sym_names) noexcept
{
    return matches_definition(entry.metadata, visibility) && compare_sym_names(entry.name);
}

bool database_reader_entry_should_be_stored(const SymbolEntryView &entry,
                                            SymbolDefinitionToPrint visibility,
                                            const StringComparator &compare_sym_names) noexcept
{
    return entry.metadata && matches_definition(*entry.metadata, visibility) && compare_sym_names(entry.name);
}

} // namespace SymFind
