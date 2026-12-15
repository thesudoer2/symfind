#include <symfind/elf/ElfParser.h>

#include "ElfParserInternal.h"

#include <cstdlib>
#include <cstring>

#include <cxxabi.h>
#include <gelf.h>
#include <libelf.h>
#include <unistd.h>

#include <limits>
#include <memory>
#include <string>

#include <symfind/utils/Expected.h>
#include <symfind/filesystem/FileWrapper.h>
#include <symfind/core/Symbol.h>


// NOLINTBEGIN(readability-identifier-length,performance-unnecessary-value-param)

namespace SymFind
{

namespace
{

const std::uint32_t elf_current_version = elf_version(EV_CURRENT);

} // namespace

struct ElfCloser
{
public:
    void operator()(Elf *elf) const noexcept
    {
        elf_end(elf);
    }
};

using ElfPtr = std::shared_ptr<Elf>;

Demangler::Demangler() noexcept : _buffer_size(256), _buffer(static_cast<char *>(std::malloc(_buffer_size)))
{
}

Demangler::~Demangler() noexcept
{
    std::free(_buffer);
}

std::string Demangler::demangle(const std::string &sym_name)
{
    int status = 0;
    char *result = abi::__cxa_demangle(sym_name.c_str(), _buffer, &_buffer_size, &status);
    if (status != 0 || result == nullptr)
    {
        return sym_name;
    }

    _buffer = result;
    return result;
}

inline ElfPtr make_elf(Elf *raw)
{
    return ElfPtr(raw, ElfCloser{});
}

bool is_symbol_defined(const GElf_Sym &sym) noexcept
{
    return sym.st_shndx != SHN_UNDEF;
}

SymbolType get_symbol_type(std::uint8_t sym_info) noexcept
{
    std::uint8_t sym_type = ELF64_ST_TYPE(sym_info);
    switch (sym_type)
    {
    case STT_NOTYPE:
        return SymbolType::NO_TYPE;
    case STT_FUNC:
        return SymbolType::FUNC;
    case STT_OBJECT:
        return SymbolType::DATA_OBJ;
    case STT_SECTION:
        return SymbolType::RELOC_SYM;
    case STT_FILE:
        return SymbolType::FILE_SYM;
    default:
        return SymbolType::UNKNOWN;
    }
}

SymbolBind get_symbol_bind(std::uint8_t sym_info) noexcept
{
    unsigned char sym_bind = ELF64_ST_BIND(sym_info);
    switch (sym_bind)
    {
    case STB_LOCAL:
        return SymbolBind::LOCAL;
    case STB_WEAK:
        return SymbolBind::WEAK;
    case STB_GLOBAL:
        return SymbolBind::GLOBAL;
    default:
        return SymbolBind::UNKNOWN;
    }
}

SymbolVisibility get_symbol_visibility(std::uint8_t sym_info) noexcept
{
    unsigned char sym_vis = ELF64_ST_VISIBILITY(sym_info);
    switch (sym_vis)
    {
    case STV_DEFAULT:
        return SymbolVisibility::DEFAULT;
    case STV_INTERNAL:
        return SymbolVisibility::INTERNAL;
    case STV_HIDDEN:
        return SymbolVisibility::HIDDEN;
    case STV_PROTECTED:
        return SymbolVisibility::PROTECTED;
    default:
        return SymbolVisibility::UNKNOWN;
    }
}

namespace
{

std::uint32_t symbol_file_offset(Elf *elf, const GElf_Sym &symbol)
{
    if (symbol.st_shndx == SHN_UNDEF || symbol.st_shndx >= SHN_LORESERVE)
    {
        return 0;
    }
    auto *section = elf_getscn(elf, symbol.st_shndx);
    GElf_Shdr header{};
    if (section == nullptr || !gelf_getshdr(section, &header) || header.sh_type == SHT_NOBITS ||
        symbol.st_value < header.sh_addr)
    {
        return 0;
    }
    auto relative_offset = symbol.st_value - header.sh_addr;
    constexpr auto max_offset = std::numeric_limits<std::uint32_t>::max();
    if (relative_offset >= header.sh_size || header.sh_offset > max_offset ||
        relative_offset > max_offset - header.sh_offset)
    {
        return 0;
    }
    return static_cast<std::uint32_t>(header.sh_offset + relative_offset);
}

bool parse_symtable(Elf *elf,
                    Elf_Scn *section,
                    const GElf_Shdr &header,
                    const TryStoreSymbolCallback &store,
                    const SymbolShouldBeIgnoredCallback &ignore,
                    SymbolSourceSection source,
                    Demangling demangling)
{
    auto *data = elf_getdata(section, nullptr);
    if (!data || header.sh_entsize == 0 || header.sh_size % header.sh_entsize != 0)
    {
        return false;
    }

    auto count = header.sh_size / header.sh_entsize;
    if (count > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    {
        return false;
    }
    for (int index = 0; index < static_cast<int>(count); ++index)
    {
        GElf_Sym symbol{};
        if (!gelf_getsym(data, index, &symbol))
        {
            return false;
        }
        if (symbol.st_name == 0)
        {
            continue;
        }
        const char *name = elf_strptr(elf, header.sh_link, symbol.st_name);
        if (!name)
        {
            return false;
        }
        if (*name == '\0')
        {
            continue;
        }

        SymbolEntry entry{
            .name = name,
            .metadata = {
                .is_defined = is_symbol_defined(symbol),
                .source_section = source,
                .type = get_symbol_type(symbol.st_info),
                .bind = get_symbol_bind(symbol.st_info),
                .visibility = get_symbol_visibility(symbol.st_other),
                .offset = symbol_file_offset(elf, symbol),
            },
        };
        if (demangling == Demangling::Enabled && entry.name.starts_with("_Z"))
        {
            static thread_local Demangler demangler;
            entry.name = demangler.demangle(entry.name);
        }
        if (!ignore(entry))
        {
            store(std::move(entry));
        }
    }
    return true;
}

bool parse_elf(Elf *elf,
               const TryStoreSymbolCallback &store,
               const SymbolShouldBeIgnoredCallback &ignore,
               Demangling demangling)
{
    Elf_Scn *section = nullptr;
    while ((section = elf_nextscn(elf, section)) != nullptr)
    {
        GElf_Shdr header{};
        if (!gelf_getshdr(section, &header))
        {
            return false;
        }
        if (header.sh_type == SHT_SYMTAB || header.sh_type == SHT_DYNSYM)
        {
            auto source = header.sh_type == SHT_SYMTAB ? SymbolSourceSection::SYMTAB : SymbolSourceSection::DYNSYM;
            if (!parse_symtable(elf, section, header, store, ignore, source, demangling))
            {
                return false;
            }
        }
    }
    return true;
}

bool parse_archive(int fd,
                   Elf *archive,
                   const TryStoreSymbolCallback &store,
                   const SymbolShouldBeIgnoredCallback &ignore,
                   Demangling demangling)
{
    auto command = ELF_C_READ;
    while (command != ELF_C_NULL)
    {
        auto member = make_elf(elf_begin(fd, command, archive));
        if (!member || !elf_getarhdr(member.get()))
        {
            return false;
        }
        if (elf_kind(member.get()) == ELF_K_ELF && !parse_elf(member.get(), store, ignore, demangling))
        {
            return false;
        }
        command = elf_next(member.get());
    }
    return true;
}

} // namespace

bool parse_symtables(const std::string &file,
                     const TryStoreSymbolCallback &store,
                     const SymbolShouldBeIgnoredCallback &ignore,
                     std::string *err_msg) noexcept
{
    return parse_symtables(file, store, ignore, err_msg, Demangling::Enabled);
}

bool parse_symtables(const std::string &file,
                     const TryStoreSymbolCallback &store,
                     const SymbolShouldBeIgnoredCallback &ignore,
                     std::string *err_msg,
                     Demangling demangling) noexcept
{
    if (elf_current_version == EV_NONE)
    {
        SET_ERR_MSG(err_msg, "libelf init failed");
        return false;
    }

    FileWrapper input(file, "r");
    const auto fd = input.get_fd();
    if (!input || !fd)
    {
        SET_ERR_MSG(err_msg, std::strerror(input ? fd.error() : input.get_errno()));
        return false;
    }
    auto elf = make_elf(elf_begin(*fd, ELF_C_READ, nullptr));
    if (!elf)
    {
        SET_ERR_MSG(err_msg, "elf_begin failed");
        return false;
    }

    bool parsed = false;
    switch (elf_kind(elf.get()))
    {
    case ELF_K_ELF:
        parsed = parse_elf(elf.get(), store, ignore, demangling);
        break;
    case ELF_K_AR:
        parsed = parse_archive(*fd, elf.get(), store, ignore, demangling);
        break;
    default:
        SET_ERR_MSG(err_msg, "Unknown file type");
        return false;
    }
    if (!parsed)
    {
        SET_ERR_MSG(err_msg, "Invalid ELF symbol table or archive");
    }
    return parsed;
}

} // namespace SymFind


// NOLINTEND(readability-identifier-length,performance-unnecessary-value-param)
