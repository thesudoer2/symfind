#include <symfind/filesystem/FSScanner.h>

#include <cstddef>
#include <cstring>

#include <format>
#include <memory>

#include <dirent.h>
#include <fcntl.h>

#include <sys/stat.h>
#include <sys/resource.h>

#include <symfind/filesystem/BindMount.h>
#include <symfind/config/Config.h>
#include <symfind/core/DictionaryBuilder.h>
#include <symfind/utils/Logger.h>
#include <symfind/filesystem/FSUtils.h>
#include <symfind/filesystem/DirWrapper.h>

#define FOUND_FILES_RESERVED_SIZE 40'000

#define MAX_FILE_NAME_SAMPLES 100'000
#define MAX_PATH_NAME_SAMPLES 100'000

#define SHARED_LIBRARY_EXTENSION ".so"
#define STATIC_LIBRARY_EXTENSION ".a"
#define OBJECT_FILE_EXTENSION ".o"
namespace
{

const std::vector<std::string> tracking_extensions{
    SHARED_LIBRARY_EXTENSION,
    OBJECT_FILE_EXTENSION,
    STATIC_LIBRARY_EXTENSION,
};

} // namespace


// NOLINTBEGIN(cppcoreguidelines-pro-type-vararg,readability-identifier-length,cppcoreguidelines-pro-bounds-array-to-pointer-decay)

namespace SymFind
{

// -----------------------------------------------------------------------------
// StringCache implementation
// -----------------------------------------------------------------------------

FSScanner::StringCache::StringID FSScanner::StringCache::store_string(const String& str) noexcept
{
    const std::lock_guard lock(_mutex);
    StringID id{};
    if (auto found_it = _str_to_id.find(str); found_it == _str_to_id.end())
    {
        // Store string in string list (id->string)
        _id_to_str.push_back(str);
        id = _id_to_str.size() - 1;

        // Store {str, id} pair in map (string->id)
        _str_to_id.try_emplace(str, id);
    }
    else
    {
        id = found_it->second;
    }
    return id;
}

FSScanner::StringCache::String FSScanner::StringCache::get_string(StringID id) const noexcept
{
    const std::lock_guard lock(_mutex);
    if (id >= _id_to_str.size())
    {
        return "";
    }
    return _id_to_str[id];
}

// -----------------------------------------------------------------------------
// FSScanner implementation
// -----------------------------------------------------------------------------

FSScanner::StringCache::StringList FSScanner::StringCache::snapshot() const
{
    const std::lock_guard lock(_mutex);
    return _id_to_str;
}

FSScanner::StringCache FSScanner::_found_files_paths_cache{};

FSScanner::FSScanner(ConfigParserPtr conf,
                     BindMount::InstancePtr bind_mount,
                     DictionaryBuilderPtr dict_builder_ptr) noexcept
    : _conf(std::move(conf)), _bind_mount(std::move(bind_mount)), _dict_builder_ptr(std::move(dict_builder_ptr))
{
    _found_files.reserve(FOUND_FILES_RESERVED_SIZE);
}

std::pair<bool, std::string> FSScanner::scan() noexcept
{
    _found_files.clear();
    DirWrapper root(_conf->get_database_scan_path());
    if (!root)
    {
        return {false, std::strerror(root.get_errno())};
    }

    auto result = scan_fs(root);
    if (!result.first)
    {
        _found_files.clear();
    }
    return result;
}

std::pair<bool, std::string> FSScanner::scan_fs(DirWrapper &dir) noexcept
{
    const std::string path = dir.get_dir_path();
    if (path.empty())
    {
        return {false, "Could not resolve the open directory's path"};
    }
    const std::string prefix = path.back() == '/' ? path : path + '/';
    const bool debug = _conf->get_debug_pruning();

    std::size_t prune_index = 0;
    if (FSHelper::string_list_contains_dir_path(_conf->get_prune_paths(), prune_index, path))
    {
        if (debug)
        {
            log_message(LogLevel::Debug, std::format("Skipping {}: in {}", path, PRUNE_PATHS_CONFIG));
        }
        return {true, {}};
    }
    if (_bind_mount && _conf->get_prune_bind_mounts() && _bind_mount->is_bind_mount(path))
    {
        if (debug)
        {
            log_message(LogLevel::Debug, std::format("Skipping {}: {}", path, PRUNE_BIND_MOUNTS_CONFIG));
        }
        return {true, {}};
    }

    const auto fd = dir.get_fd();
    const auto parent_stat = dir.get_stat();
    if (!fd || !parent_stat)
    {
        return {false, std::format("Could not inspect {}: {}", path, std::strerror(fd ? parent_stat.error() : fd.error()))};
    }

    const auto &prune_names = _conf->get_prune_names();
    for (const dirent &item : dir)
    {
        const std::string name = item.d_name;
        if (name.empty() || name == "." || name == "..")
        {
            continue;
        }

        bool regular = item.d_type == DT_REG;
        bool directory = item.d_type == DT_DIR;
        if (item.d_type == DT_UNKNOWN)
        {
            struct stat info{};
            if (::fstatat(*fd, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) == 0)
            {
                regular = S_ISREG(info.st_mode);
                directory = S_ISDIR(info.st_mode);
            }
        }

        if (regular && FSHelper::filename_has_any_of_extensions(name, tracking_extensions))
        {
            if (_dict_builder_ptr && file_name_samples < MAX_FILE_NAME_SAMPLES)
            {
                _dict_builder_ptr->add_sample(name);
                ++file_name_samples;
            }

            const auto path_id = _found_files_paths_cache.store_string(prefix);
            _found_files.emplace_back(name, path_id);
        }
        if (!directory)
        {
            continue;
        }
        if (std::ranges::find(prune_names, name) != prune_names.end())
        {
            if (debug)
            {
                log_message(LogLevel::Debug, std::format("Skipping {}{}: in {}", prefix, name, PRUNE_NAMES_CONFIG));
            }
            continue;
        }

        DirWrapper child(name, *fd);
        if (!child)
        {
            if (debug)
            {
                log_message(LogLevel::Debug, std::format("Opening {}{} failed: {}", prefix, name, std::strerror(child.get_errno())));
            }
            continue;
        }

        const auto stat = child.get_stat();
        const auto child_path = prefix + name;
        if (!stat || (*stat)->st_dev != (*parent_stat)->st_dev)
        {
            if (FSHelper::filesystem_is_excluded(_conf->get_prune_fs(), child_path))
            {
                if (debug)
                {
                    log_message(LogLevel::Debug, std::format("Skipping {}: excluded filesystem type", child_path));
                }
                continue;
            }
            if (!stat)
            {
                return {false, std::format("Could not inspect {}: {}", child_path, std::strerror(stat.error()))};
            }
        }

        if (_dict_builder_ptr && path_name_samples < MAX_PATH_NAME_SAMPLES)
        {
            _dict_builder_ptr->add_sample(name);
            ++path_name_samples;
        }
        // Each stack frame owns its DIR stream, including when a child scan fails.
        if (auto result = scan_fs(child); !result.first)
        {
            return result;
        }
    }

    if (dir.get_errno() != 0)
    {
        return {false, std::format("Could not read {}: {}", path, std::strerror(dir.get_errno()))};
    }
    return {true, {}};
}

const FSScanner::FileList &FSScanner::get_found_files() const noexcept
{
    return _found_files;
}

std::string FSScanner::get_file_info_full_path(const FileInfo &file_info) noexcept
{
    return std::string(FSScanner::_found_files_paths_cache.get_string(file_info.path_id) + file_info.name);
}

} // namespace SymFind

// NOLINTEND(cppcoreguidelines-pro-type-vararg,readability-identifier-length,cppcoreguidelines-pro-bounds-array-to-pointer-decay)
