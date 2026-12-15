#pragma once

#include <gelf.h>

#include <symfind/core/Symbol.h>

namespace SymFind
{

class Demangler final
{
public:
    Demangler() noexcept;
    ~Demangler() noexcept;

    Demangler(const Demangler &) = delete;
    Demangler(Demangler &&) = delete;
    Demangler &operator=(const Demangler &) = delete;
    Demangler &operator=(Demangler &&) = delete;

    std::string demangle(const std::string &sym_name);

private:
    std::size_t _buffer_size;
    char *_buffer;
};

bool is_symbol_defined(const GElf_Sym &sym) noexcept;
SymbolType get_symbol_type(std::uint8_t sym_info) noexcept;
SymbolBind get_symbol_bind(std::uint8_t sym_info) noexcept;
SymbolVisibility get_symbol_visibility(std::uint8_t sym_vis) noexcept;

} // namespace SymFind
