#include <symfind/database/DatabaseBuilder.h>

#include <cerrno>
#include <cstddef>
#include <future>
#include <limits>
#include <unordered_map>
#include <format>

#include <cstdint>
#include <sys/stat.h>
#include <unistd.h>

#include <zstd.h>

#include <symfind/config/Config.h>
#include <symfind/database/Database.h>
#include <symfind/database/DatabaseBuilderUtils.h>
#include <symfind/database/DatabaseReader.h>
#include <symfind/database/DatabaseWriter.h>
#include <symfind/core/DictionaryBuilder.h>
#include <symfind/elf/ElfParser.h>
#include <symfind/filesystem/FSScanner.h>
#include <symfind/filesystem/FileWrapper.h>
#include <symfind/utils/Global.h>
#include <symfind/utils/Logger.h>
#include <symfind/utils/Threading.h>
#include <symfind/database/ZSTDDictionary.h>

#define MAX_SYMBOL_NAME_SAMPLES 100'000

namespace SymFind
{

namespace
{

class PendingDatabase
{
public:
    explicit PendingDatabase(const std::string &destination) : path(destination + ".tmp.XXXXXX")
    {
        fd = ::mkstemp(path.data());
    }

    ~PendingDatabase()
    {
        if (fd >= 0)
        {
            ::close(fd);
            if (!path.empty())
            {
                ::unlink(path.c_str());
            }
        }
    }

    PendingDatabase(const PendingDatabase &) = delete;
    PendingDatabase &operator=(const PendingDatabase &) = delete;

    bool publish(const std::string &destination)
    {
        struct stat existing{};
        if (::stat(destination.c_str(), &existing) == 0 && S_ISREG(existing.st_mode) &&
            ::fchmod(fd, existing.st_mode & 0777) != 0)
        {
            return false;
        }
        int synced;
        do
        {
            synced = ::fsync(fd);
        } while (synced < 0 && errno == EINTR);

        if (synced < 0 || ::rename(path.c_str(), destination.c_str()) != 0)
        {
            return false;
        }
        path.clear();
        return true;
    }

    std::string path;
    int fd;
};

FileFingerprint fingerprint(const std::string &path)
{
    struct stat status{};
    if (::stat(path.c_str(), &status) != 0 || !S_ISREG(status.st_mode))
    {
        return {};
    }
    return {
        .device = status.st_dev,
        .inode = status.st_ino,
        .size = static_cast<std::uint64_t>(status.st_size),
        .modified_seconds = status.st_mtim.tv_sec,
        .modified_nanoseconds = status.st_mtim.tv_nsec,
        .changed_seconds = status.st_ctim.tv_sec,
        .changed_nanoseconds = status.st_ctim.tv_nsec,
        .reusable = 1,
    };
}

void parse_files(const FileIDList &chunk, const FileIDList &pending, const std::vector<std::string> &paths,
                 std::vector<FileFingerprint> &before, HashMap &symbols, bool verbose)
{
    SymbolEntries entries;
    const TryStoreSymbolCallback store = [&](SymbolEntry &&entry) {
        entries.push_back(std::move(entry));
    };
    for (FileID index : chunk)
    {
        const auto id = pending[index];
        const auto &path = paths[id];
        entries.clear();
        std::string error;
        if (!parse_symtables(path, store, ACCEPT_ALL_SYMBOLS, &error))
        {
            before[id] = {};
            if (verbose)
            {
                log_message(LogLevel::Debug, std::format("Parsing {} failed: {}", path, error));
            }
            continue;
        }
        if (!before[id].reusable || fingerprint(path) != before[id])
        {
            before[id] = {};
            if (verbose)
            {
                log_message(LogLevel::Debug, std::format("Skipping {}: file changed during parsing", path));
            }
            continue;
        }
        for (auto &entry : entries)
        {
            symbols[std::move(entry.name)].push_back(SymbolRef{.file_id = id, .metadata = entry.metadata});
        }
    }
}

} // namespace

bool DatabaseBuilder::store_db(const FSScanner &fsscanner,
                               ConfigParserPtr conf, // NOLINT
                               const HashMap &symtable,
                               const std::vector<FileFingerprint> &fingerprints,
                               DictionaryBuilderPtr dict_builder, // NOLINT
                               const std::string &db_path,
                               std::string *err_msg) noexcept
{
    DatabaseWriter db(db_path); // NOLINT
    if (!db)
    {
        SET_ERR_MSG(err_msg, std::format("{}: {}", std::strerror(db.get_errno()), db_path));
        return false;
    }

    CompressionOptions with_dict{.cdict = nullptr};
    FileWrapper::Offset_t ftell{0};

    Database::DatabaseHeader db_hdr;
    db_hdr.magic = DATABASE_HEADER_MAGIC;
    db_hdr.version = DATABASE_HEADER_VERSION_NUMBER;
    if (!DatabaseWriter::write_database_buffer(db, &db_hdr, sizeof(Database::DatabaseHeader), ftell))
    {
        SET_ERR_MSG(err_msg, std::strerror(db.get_errno()));
        return false;
    }

    const std::string &conf_block_data = conf->get_conf_block();
    db_hdr.conf_block_offset = ftell;
    db_hdr.conf_block_length = conf_block_data.length();
    if (!DatabaseWriter::write_database_buffer(db, conf_block_data.data(), conf_block_data.size(), ftell, err_msg))
    {
        SET_ERR_MSG(err_msg, std::strerror(db.get_errno()));
        return false;
    }

    std::string dictionary;
    if (dict_builder && dict_builder->train(dictionary))
    {
        with_dict.cdict = DictionaryBuilder::create_compression_dictionary(dictionary.data(), dictionary.size());
        if (!with_dict.cdict)
        {
            SET_ERR_MSG(err_msg, "Could not create Zstandard compression dictionary");
            return false;
        }
        db_hdr.zstd_dictionary_offset = ftell;
        db_hdr.zstd_dictionary_length = dictionary.length();

        if (!DatabaseWriter::write_database_buffer(db, dictionary.data(), dictionary.size(), ftell, err_msg))
        {
            SET_ERR_MSG(err_msg, std::strerror(db.get_errno()));
            return false;
        }
    }

    // ---- Parallel build phase ----

    const auto path_list = FSScanner::_found_files_paths_cache.snapshot();

    std::string file_table_err;
    std::string path_table_err;
    std::string sym_index_err;
    std::string trigram_err;

    auto file_table_fut =
        std::async(std::launch::async, [&] { return build_file_table(fsscanner, with_dict, &file_table_err); });
    auto path_table_fut =
        std::async(std::launch::async, [&] { return build_path_table(path_list, with_dict, &path_table_err); });
    auto sym_index_fut =
        std::async(std::launch::async, [&] { return build_symbol_index(symtable, with_dict, &sym_index_err); });
    auto trigram_fut = std::async(std::launch::async, [&] { return build_trigram_index(symtable, &trigram_err); });

    auto file_table_built = file_table_fut.get();
    auto path_table_built = path_table_fut.get();
    auto sym_index_built = sym_index_fut.get();
    auto trigram_built = trigram_fut.get();

    if (!file_table_built)
    {
        SET_ERR_MSG(err_msg, file_table_err);
        return false;
    }
    if (!path_table_built)
    {
        SET_ERR_MSG(err_msg, path_table_err);
        return false;
    }
    if (!sym_index_built)
    {
        SET_ERR_MSG(err_msg, sym_index_err);
        return false;
    }
    if (!trigram_built)
    {
        SET_ERR_MSG(err_msg, trigram_err);
        return false;
    }

    // ---- Sequential commit phase ----

    // Fixed order matching the original layout; `ftell` is only touched here.
    auto ft_hdr = commit_file_table(db, ftell, *file_table_built, err_msg);
    if (!ft_hdr)
    {
        return false;
    }
    db_hdr.file_table_hdr = *ft_hdr;

    auto pt_hdr = commit_path_table(db, ftell, *path_table_built, err_msg);
    if (!pt_hdr)
    {
        return false;
    }
    db_hdr.path_table_hdr = *pt_hdr;

    auto si_hdr = commit_symbol_index(db, ftell, *sym_index_built, err_msg);
    if (!si_hdr)
    {
        return false;
    }
    db_hdr.sym_index_hdr = *si_hdr;

    auto tg_hdr = commit_trigram_index(db, ftell, *trigram_built, err_msg);
    if (!tg_hdr)
    {
        return false;
    }
    db_hdr.trigram_index_hdr = *tg_hdr;

    if (!DatabaseWriter::write_database_buffer(db, fingerprints.data(), fingerprints.size() * sizeof(FileFingerprint),
                                               ftell, err_msg))
    {
        return false;
    }

    ftell = 0;
    return DatabaseWriter::write_database_buffer(db, &db_hdr, sizeof(db_hdr), ftell, err_msg);
}

DatabaseBuilder::DatabaseBuilder(ConfigParserPtr conf,
                                 const FSScanner &fsscanner,
                                 DictionaryBuilderPtr dict_builder_ptr,
                                 bool verbose) noexcept
    : _conf(std::move(conf)), _fsscanner(fsscanner),
      _dict_builder_ptr(std::move(dict_builder_ptr)), _verbose(verbose)
{
}

std::vector<bool> DatabaseBuilder::reuse_existing(const std::vector<std::string> &paths,
                                                const std::vector<FileFingerprint> &fingerprints,
                                                HashMap &symbols) const
{
    DatabaseReader prior(_conf);
    if (!prior.open(_conf->get_database_path()) || !prior.read_header() ||
        prior._db_hdr->version != DATABASE_HEADER_VERSION_NUMBER ||
        !prior.read_zstd_dictionary() || !prior.read_file_table() ||
        !prior.read_path_table())
    {
        return {};
    }

    const auto &trigrams = prior._db_hdr->trigram_index_hdr;
    const auto start = static_cast<std::uint64_t>(trigrams.trigram_postings_compressed_offset) +
        trigrams.trigram_postings_compressed_length;
    if (start > prior._mf.size() || prior._mf.size() - start !=
        static_cast<std::uint64_t>(prior._files_count) * sizeof(FileFingerprint))
    {
        return {};
    }

    std::unordered_map<std::string_view, FileID> by_path;
    for (FileID id = 0; id < paths.size(); ++id)
    {
        by_path.try_emplace(paths[id], id);
    }

    constexpr FileID no_match = std::numeric_limits<FileID>::max();
    FileIDList new_ids(prior._files_count, no_match);
    std::vector<bool> reused(paths.size());
    for (FileID old_id = 0; old_id < prior._files_count; ++old_id)
    {
        const auto path = prior.file_path_for(old_id);
        if (!path)
        {
            return {};
        }
        const auto match = by_path.find(*path);
        if (match == by_path.end())
        {
            continue;
        }
        FileFingerprint before{};
        std::memcpy(&before, prior._mf.data() + start + static_cast<std::size_t>(old_id) * sizeof(before), sizeof(before));
        const auto id = match->second;
        if (before.reusable == 1 && before == fingerprints[id])
        {
            new_ids[old_id] = id;
            reused[id] = true;
        }
    }
    if (std::ranges::none_of(reused, [](bool same) { return same; }) || !prior.read_symbol_index())
    {
        return {};
    }

    HashMap cached;
    for (std::uint32_t index = 0; index < prior._symbols_count; ++index)
    {
        const auto name = prior.symbol_name_for(index);
        const auto refs = prior.symbol_refs_for(index);
        if (!name || !refs)
        {
            return {};
        }
        SymbolRefs *current_refs = nullptr;
        for (const SymbolRef &old : *refs)
        {
            if (old.file_id >= new_ids.size())
            {
                return {};
            }
            const auto id = new_ids[old.file_id];
            if (id != no_match)
            {
                if (!current_refs)
                {
                    current_refs = &cached[std::string(*name)];
                }
                current_refs->push_back(SymbolRef{.file_id = id, .metadata = old.metadata});
            }
        }
    }
    symbols = std::move(cached);
    return reused;
}

void DatabaseBuilder::merge_symtables(HashMapList &symtables, HashMap &merged_symtable) noexcept
{
    for (auto &symtable : symtables)
    {
        for (auto &[sym_name, sym_refs] : symtable)
        {
            auto [iter, inserted] = merged_symtable.try_emplace(std::move(sym_name));

            if (inserted) // New element inserted
            {
                // Add symbol name sample to dictionary if exists.
                if (_dict_builder_ptr && ++symbol_name_samples <= MAX_SYMBOL_NAME_SAMPLES)
                {
                    _dict_builder_ptr->add_sample(iter->first);
                }

                iter->second = std::move(sym_refs);
            }
            else // The key already existed
            {
                for (const auto &sym_ref : sym_refs)
                {
                    iter->second.push_back(sym_ref);
                }
            }
        }
    }
}

bool DatabaseBuilder::build(std::string *err_msg) noexcept
{
    const auto &destination = _conf->get_database_path();
    if (destination.empty())
    {
        SET_ERR_MSG(err_msg, "Database path is empty");
        return false;
    }
    PendingDatabase output(destination);
    if (output.fd < 0)
    {
        SET_ERR_MSG(err_msg, std::format("{}: {}", destination, std::strerror(errno)));
        return false;
    }

    std::vector<std::string> paths;
    std::vector<FileFingerprint> fingerprints;
    for (const auto &file : _fsscanner.get_found_files())
    {
        paths.push_back(FSScanner::get_file_info_full_path(file));
        fingerprints.push_back(fingerprint(paths.back()));
    }

    HashMap reused_symbols;
    const auto reused = reuse_existing(paths, fingerprints, reused_symbols);
    FileIDList pending;
    for (FileID id = 0; id < paths.size(); ++id)
    {
        if (reused.empty() || !reused[id])
        {
            pending.push_back(id);
        }
    }
    if (_verbose)
    {
        log_message(LogLevel::Debug, std::format("Reused {} of {} candidate files", paths.size() - pending.size(), paths.size()));
    }

    const auto threads = pending.empty() ? 0 : get_proper_thread_count_to_process_list(pending.size());
    HashMapList symtables(threads);
    {
        ThreadList workers;
        if (threads != 0)
        {
            auto chunks = compute_file_id_chunks(pending.size(), threads);
            workers.reserve(threads);
            for (std::size_t index = 0; index < chunks.size(); ++index)
            {
                workers.emplace_back(parse_files, std::move(chunks[index]), std::cref(pending), std::cref(paths),
                                     std::ref(fingerprints), std::ref(symtables[index]), _verbose);
            }
        }
    }

    symtables.push_back(std::move(reused_symbols));
    HashMap merged;
    symbol_name_samples = 0;
    merge_symtables(symtables, merged);
    if (!store_db(_fsscanner, _conf, merged, fingerprints, _dict_builder_ptr, output.path, err_msg))
    {
        return false;
    }
    if (!output.publish(destination))
    {
        SET_ERR_MSG(err_msg, std::format("Could not publish {}: {}", destination, std::strerror(errno)));
        return false;
    }
    return true;
}

} // namespace SymFind
