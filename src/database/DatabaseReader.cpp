#include <symfind/database/DatabaseReader.h>

#include <bit>
#include <format>
#include <iostream>
#include <numeric>
#include <string_view>

#include <cstring>

#include <symfind/config/Config.h>
#include <symfind/core/DictionaryBuilder.h>
#include <symfind/database/Database.h>
#include <symfind/utils/Global.h>
#include <symfind/utils/Logger.h>
#include <symfind/core/Symbol.h>
#include <symfind/core/TrigramUtils.h>
#include <symfind/database/ZSTDCompressor.h>

namespace SymFind
{

namespace
{

bool contains_range(std::size_t size, std::uint64_t offset, std::uint64_t length)
{
    return offset <= size && length <= size - offset;
}

} // namespace

DatabaseReader::DatabaseReader(ConfigParserPtr conf) noexcept : _conf(std::move(conf))
{
}

bool DatabaseReader::open(const std::string &db_path, std::string *err_msg) noexcept
{
    return _mf.open(db_path, err_msg);
}

bool DatabaseReader::read_header(std::string *err_msg) noexcept
{
    if (_mf.size() < sizeof(Database::DatabaseHeader))
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Truncated header");
        return false;
    }

    _db_hdr = reinterpret_cast<const Database::DatabaseHeader *>(_mf.data()); // NOLINT

    if (static_cast<std::uint64_t>(_db_hdr->magic) != DATABASE_HEADER_MAGIC)
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Bad magic!");
        return false;
    }

    if (_db_hdr->version != DATABASE_HEADER_VERSION_NUMBER &&
        _db_hdr->version != DATABASE_HEADER_LEGACY_VERSION_NUMBER)
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Bad version!");
        return false;
    }

    return true;
}

bool DatabaseReader::read_conf_block(std::string *err_msg) noexcept
{
    if (!contains_range(_mf.size(), _db_hdr->conf_block_offset, _db_hdr->conf_block_length))
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Invalid configuration block");
        return false;
    }
    // NOLINTNEXTLINE
    _conf_block = std::string_view(reinterpret_cast<const char *>(_mf.data()) + _db_hdr->conf_block_offset,
                                   _db_hdr->conf_block_length);

    if (_conf_block != _conf->get_conf_block())
    {
        log_message(LogLevel::Warning, "configuration changed since the last database update");
    }

    return true;
}

bool DatabaseReader::read_zstd_dictionary(std::string *err_msg) noexcept
{
    const auto offset = _db_hdr->zstd_dictionary_offset;
    const auto length = _db_hdr->zstd_dictionary_length;
    if (length == 0)
    {
        return true;
    }
    if (!contains_range(_mf.size(), offset, length))
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Invalid dictionary block");
        return false;
    }

    _with_dict_opt.ddict = DictionaryBuilder::create_decompression_dictionary(_mf.data() + offset, length);
    if (!_with_dict_opt.ddict)
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Could not create decompression dictionary");
        return false;
    }
    return true;
}

bool DatabaseReader::read_file_table(std::string *err_msg) noexcept
{
    const Database::FileTableHeader &ft_hdr = _db_hdr->file_table_hdr;

    bool decomp_res{false};

    // Decompress file table block
    decomp_res = decompress_block(ft_hdr.file_index_compressed_offset,
                                  ft_hdr.file_index_compressed_length,
                                  ft_hdr.file_index_uncompressed_length,
                                  _no_dict_opt,
                                  _file_table_buf,
                                  err_msg);

    if (!decomp_res)
    {
        return false;
    }

    if (_file_table_buf.size() % sizeof(FileTable) != 0 ||
        _file_table_buf.size() / sizeof(FileTable) != ft_hdr.files_count)
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Invalid file table size");
        return false;
    }

    _file_table = reinterpret_cast<const FileTable *>(_file_table_buf.data()); // NOLINT
    _files_count = _file_table_buf.size() / sizeof(FileTable);

    // Decompress file names block
    decomp_res = decompress_block(ft_hdr.file_names_compressed_offset,
                                  ft_hdr.file_names_compressed_length,
                                  ft_hdr.file_names_uncompressed_length,
                                  _with_dict_opt,
                                  _file_names_buf,
                                  err_msg);

    if (!decomp_res)
    {
        return false; // NOLINT
    }

    return true;
}

bool DatabaseReader::read_path_table(std::string *err_msg) noexcept
{
    const Database::PathTableHeader &pt_hdr = _db_hdr->path_table_hdr;

    bool decomp_res{false};

    // Decompress path table block
    decomp_res = decompress_block(pt_hdr.path_index_compressed_offset,
                                  pt_hdr.path_index_compressed_length,
                                  pt_hdr.path_index_uncompressed_length,
                                  _no_dict_opt,
                                  _path_table_buf,
                                  err_msg);

    if (!decomp_res)
    {
        return false;
    }

    if (_path_table_buf.size() % sizeof(PathIndex) != 0 ||
        _path_table_buf.size() / sizeof(PathIndex) != pt_hdr.paths_count)
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Invalid path table size");
        return false;
    }

    _path_table = reinterpret_cast<const PathIndex *>(_path_table_buf.data()); // NOLINT
    _paths_count = _path_table_buf.size() / sizeof(PathIndex);

    // Decompress path names block
    decomp_res = decompress_block(pt_hdr.path_names_compressed_offset,
                                  pt_hdr.path_names_compressed_length,
                                  pt_hdr.path_names_uncompressed_length,
                                  _with_dict_opt,
                                  _path_names_buf,
                                  err_msg);

    if (!decomp_res)
    {
        return false; // NOLINT
    }

    return true;
}

bool DatabaseReader::read_symbol_index(std::string *err_msg) noexcept
{
    const Database::SymbolIndexHeader &si_hdr = _db_hdr->sym_index_hdr;

    bool decomp_res{false};

    // Decompress symbol index block
    decomp_res = decompress_block(si_hdr.symbol_index_compressed_offset,
                                  si_hdr.symbol_index_compressed_length,
                                  si_hdr.symbol_index_uncompressed_length,
                                  _no_dict_opt,
                                  _symbol_index_buf,
                                  err_msg);

    if (!decomp_res)
    {
        return false;
    }

    if (_symbol_index_buf.size() % sizeof(SymbolIndex) != 0 ||
        _symbol_index_buf.size() / sizeof(SymbolIndex) != si_hdr.symbols_count)
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Invalid symbol index size");
        return false;
    }

    _symbol_index = reinterpret_cast<const SymbolIndex *>(_symbol_index_buf.data()); // NOLINT
    _symbols_count = _symbol_index_buf.size() / sizeof(SymbolIndex);

    // Decompress symbol names block
    decomp_res = decompress_block(si_hdr.symbol_names_compressed_offset,
                                  si_hdr.symbol_names_compressed_length,
                                  si_hdr.symbol_names_uncompressed_length,
                                  _with_dict_opt,
                                  _symbol_names_buf,
                                  err_msg);

    if (!decomp_res)
    {
        return false;
    }

    // Decompress symbol metadata block
    decomp_res = decompress_block(si_hdr.symbol_metadata_compressed_offset,
                                  si_hdr.symbol_metadata_compressed_length,
                                  si_hdr.symbol_metadata_uncompressed_length,
                                  _no_dict_opt,
                                  _symbol_metadata_buf,
                                  err_msg);

    if (!decomp_res)
    {
        return false; // NOLINT
    }

    return true;
}

bool DatabaseReader::read_trigram_index(std::string *err_msg) noexcept
{
    const Database::TrigramIndexHeader &tg_hdr = _db_hdr->trigram_index_hdr;

    bool decomp_res{false};

    // Decompress trigram index block
    decomp_res = decompress_block(tg_hdr.trigram_index_compressed_offset,
                                  tg_hdr.trigram_index_compressed_length,
                                  tg_hdr.trigram_index_uncompressed_length,
                                  _no_dict_opt,
                                  _trigram_slots_buf,
                                  err_msg);

    if (!decomp_res)
    {
        return false;
    }

    if (!std::has_single_bit(tg_hdr.trigram_index_capacity) ||
        _trigram_slots_buf.size() % sizeof(TrigramSlot) != 0 ||
        _trigram_slots_buf.size() / sizeof(TrigramSlot) != tg_hdr.trigram_index_capacity)
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Invalid trigram index size");
        return false;
    }

    _trigram_slots = reinterpret_cast<const TrigramSlot *>(_trigram_slots_buf.data()); // NOLINT
    _trigram_capacity = tg_hdr.trigram_index_capacity;

    // Decompress trigram postings block
    decomp_res = decompress_block(tg_hdr.trigram_postings_compressed_offset,
                                  tg_hdr.trigram_postings_compressed_length,
                                  tg_hdr.trigram_postings_uncompressed_length,
                                  _no_dict_opt,
                                  _trigram_postings_buf,
                                  err_msg);

    if (!decomp_res)
    {
        return false;
    }

    if (_trigram_postings_buf.size() % sizeof(std::uint32_t) != 0 ||
        _trigram_postings_buf.size() / sizeof(std::uint32_t) != tg_hdr.trigram_postings_count)
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Invalid trigram postings size");
        return false;
    }

    _trigram_postings = reinterpret_cast<const std::uint32_t *>(_trigram_postings_buf.data()); // NOLINT

    return true;
}

bool DatabaseReader::decompress_database(std::string *err_msg) noexcept
{
    return is_mapped_file_open(err_msg) && read_header(err_msg) && read_conf_block(err_msg) &&
           read_zstd_dictionary(err_msg) && read_file_table(err_msg) && read_path_table(err_msg) &&
           read_symbol_index(err_msg) && read_trigram_index(err_msg);
}

// NOLINTNEXTLINE
std::optional<DatabaseReader::SymbolLookupResultList> DatabaseReader::find_symbol_references(
    ConfigParserPtr conf, // NOLINT
    const std::string &symbol_name,
    const IgnoreEntryCallback &ignore_entry,
    std::string *err_msg,
    StringComparatorType search_type) noexcept
{
    DatabaseReader db_rdr(conf);

    if (!db_rdr.open(conf->get_database_path(), err_msg))
    {
        return {};
    }

    if (!db_rdr.decompress_database(err_msg))
    {
        return {};
    }

    if (symbol_name.empty())
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Empty symbol query");
        return {};
    }

    std::vector<std::uint32_t> candidate_ids;
    if (search_type == StringComparatorType_DEFAULT)
    {
        // Only exact matching requires every padded query trigram.
        TrigramCodeList trigrams;
        for_each_trigram(symbol_name, [&](TrigramCode code) { trigrams.push_back(code); });
        std::ranges::sort(trigrams);
        trigrams.erase(std::ranges::unique(trigrams).begin(), trigrams.end());

        std::unordered_map<std::uint32_t, std::size_t> match_counts;
        for (TrigramCode code : trigrams)
        {
            for (std::uint32_t sym_id : db_rdr.lookup_trigram(code))
            {
                ++match_counts[sym_id];
            }
        }
        for (const auto &[sym_id, shared] : match_counts)
        {
            if (shared == trigrams.size())
            {
                candidate_ids.push_back(sym_id);
            }
        }
        std::ranges::sort(candidate_ids);
    }
    else
    {
        // A regex or fuzzy match may share none of the query's trigrams.
        candidate_ids.resize(db_rdr._symbols_count);
        std::iota(candidate_ids.begin(), candidate_ids.end(), 0U);
    }

    SymbolLookupResultList results;
    for (std::uint32_t sym_id : candidate_ids)
    {
        auto name = db_rdr.symbol_name_for(sym_id);
        if (!name)
        {
            SET_ERR_MSG(err_msg, "DatabaseReader: Invalid symbol name");
            return {};
        }
        if (search_type == StringComparatorType_DEFAULT && *name != symbol_name)
        {
            continue;
        }
        auto refs = db_rdr.symbol_refs_for(sym_id);
        if (!refs)
        {
            SET_ERR_MSG(err_msg, "DatabaseReader: Invalid symbol metadata");
            return {};
        }

        SymbolLookupResult result{.symbol_name = std::string(*name), .references = {}};
        for (const SymbolRef &ref : *refs)
        {
            if (const SymbolMetaData &metadata = ref.metadata;
                ignore_entry(SymbolEntryView{.name = *name, .metadata = &metadata}))
            {
                continue;
            }

            auto path = db_rdr.file_path_for(ref.file_id);
            if (!path)
            {
                SET_ERR_MSG(err_msg, "DatabaseReader: Invalid file reference");
                return {};
            }
            result.references.push_back(FileReference{.full_path = std::move(*path), .metadata = ref.metadata});
        }

        if (search_type == StringComparatorType_DEFAULT || !result.references.empty())
        {
            results.push_back(std::move(result));
        }
    }

    if (results.empty())
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Symbol not found");
        return {};
    }

    return results;
}

void DatabaseReader::print_symbol_lookup_results(const SymbolLookupResultList &results) noexcept
{
    for (const auto& res : results)
    {
        for (const auto& sym_ref : res.references)
        {
            std::string sym_is_defined = sym_ref.metadata.is_defined ? "DEFINED" : "UNDEFINED";
            std::string sym_bind = SymFind::symbol_bind_to_str(sym_ref.metadata.bind);
            std::string sym_type = SymFind::symbol_type_to_str(sym_ref.metadata.type);
            std::string sym_visibility = SymFind::symbol_visibility_to_str(sym_ref.metadata.visibility);
            std::string sym_src_sec = SymFind::symbol_source_section_to_str(sym_ref.metadata.source_section);

            std::cout << sym_ref.full_path << ":\n";
            std::cout << std::format(
                "\t{}sym_name:{} {} | {}DEF:{} {} | {}SRC SECTION:{} {} | {}TYPE:{} {} | {}BIND:{} {} | {}VISIBILITY:{} {}\n\n",
                COLOR_YELLOW,
                COLOR_RESET,
                res.symbol_name,
                COLOR_YELLOW,
                COLOR_RESET,
                sym_is_defined,
                COLOR_YELLOW,
                COLOR_RESET,
                sym_src_sec,
                COLOR_YELLOW,
                COLOR_RESET,
                sym_type,
                COLOR_YELLOW,
                COLOR_RESET,
                sym_bind,
                COLOR_YELLOW,
                COLOR_RESET,
                sym_visibility
            );
        }
    }
}

std::uint32_t get_trigram_capacity_bits(std::uint32_t trigram_cap) noexcept
{
    return (trigram_cap != 0) ? static_cast<std::uint32_t>(std::countr_zero(trigram_cap)) : std::uint32_t{0};
}

std::span<const TrigramCode> DatabaseReader::lookup_trigram(TrigramCode code) noexcept
{
    std::uint32_t trigram_capacity_bits = get_trigram_capacity_bits(_trigram_capacity);

    if (_trigram_capacity == 0)
    {
        return {};
    }

    std::uint64_t idx = trigram_home_slot(code, trigram_capacity_bits);

    for (std::size_t probe = 0; probe < _trigram_capacity; ++probe)
    {
        const TrigramSlot &slot = _trigram_slots[idx]; // NOLINT

        if (slot.trigram_code == TRIGRAM_EMPTY_SLOT)
        {
            return {};
        }

        if (slot.trigram_code == code)
        {
            if (!contains_range(_trigram_postings_buf.size() / sizeof(std::uint32_t), slot.posting_offset,
                                slot.posting_count))
            {
                return {};
            }
            return {_trigram_postings + slot.posting_offset, slot.posting_count}; // NOLINT
        }

        idx = (idx + 1) & (_trigram_capacity - 1);
    }
    return {};
}

std::optional<std::string_view> DatabaseReader::symbol_name_for(std::uint32_t id) const noexcept
{
    if (id >= _symbols_count)
    {
        return {};
    }
    const auto &symbol = _symbol_index[id];
    if (!contains_range(_symbol_names_buf.size(), symbol.name_offset, symbol.name_length))
    {
        return {};
    }
    return std::string_view(_symbol_names_buf).substr(symbol.name_offset, symbol.name_length);
}

std::optional<std::span<const SymbolRef>> DatabaseReader::symbol_refs_for(std::uint32_t id) const noexcept
{
    if (id >= _symbols_count)
    {
        return {};
    }
    const auto &symbol = _symbol_index[id];
    if (symbol.metadata_length % sizeof(SymbolRef) != 0 ||
        !contains_range(_symbol_metadata_buf.size(), symbol.metadata_offset, symbol.metadata_length))
    {
        return {};
    }
    const auto *data = _symbol_metadata_buf.data() + symbol.metadata_offset;
    const auto count = symbol.metadata_length / sizeof(SymbolRef);
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto defined = static_cast<unsigned char>(
            data[i * sizeof(SymbolRef) + offsetof(SymbolRef, metadata) + offsetof(SymbolMetaData, is_defined)]);
        if (defined > 1)
        {
            return {};
        }
    }
    return std::span<const SymbolRef>(reinterpret_cast<const SymbolRef *>(data), count);
}

std::optional<std::string> DatabaseReader::file_path_for(std::uint32_t id) const noexcept
{
    if (id >= _files_count)
    {
        return {};
    }
    const auto &file = _file_table[id];
    if (file.path_id >= _paths_count || !contains_range(_file_names_buf.size(), file.name_offset, file.name_length))
    {
        return {};
    }
    const auto &path = _path_table[file.path_id];
    if (!contains_range(_path_names_buf.size(), path.name_offset, path.name_length))
    {
        return {};
    }
    std::string full_path = _path_names_buf.substr(path.name_offset, path.name_length);
    if (!full_path.empty() && full_path.back() != '/')
    {
        full_path += '/';
    }
    full_path.append(_file_names_buf, file.name_offset, file.name_length);
    return full_path;
}

bool DatabaseReader::is_mapped_file_open(std::string *err_msg) noexcept
{
    if (!_mf)
    {
        SET_ERR_MSG(err_msg, std::strerror(_mf.get_errno()));
        return false;
    }

    return true;
}

bool DatabaseReader::decompress_block(FileOffset compressed_data_offset,
                                      std::uint32_t compressed_data_len,
                                      std::uint32_t uncompressed_data_len,
                                      const DecompressionOptions &decomp_opts,
                                      std::string &out_buf,
                                      std::string *err_msg) noexcept
{
    if (!_mf)
    {
        SET_ERR_MSG(err_msg, std::strerror(_mf.get_errno()));
        return false;
    }

    if (!contains_range(_mf.size(), compressed_data_offset, compressed_data_len))
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Block exceeds file size");
        return false;
    }
    const auto *data = _mf.data() + compressed_data_offset;
    const auto frame_size = ZSTD_getFrameContentSize(data, compressed_data_len);
    if (frame_size != uncompressed_data_len)
    {
        SET_ERR_MSG(err_msg, "DatabaseReader: Invalid compressed block size");
        return false;
    }
    return _zstd.decompress(data, compressed_data_len, uncompressed_data_len, out_buf, decomp_opts, err_msg);

}

} // namespace SymFind
