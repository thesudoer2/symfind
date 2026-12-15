#pragma once

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include <memory>

#include <symfind/config/Config.h>
#include <symfind/filesystem/FileWrapper.h>
#include <symfind/utils/Singleton.h>

namespace SymFind
{

using DeviceMajor = std::uint32_t;
using DeviceMinor = std::uint32_t;

struct Mount
{
    int id = -1;
    int parent_id = -1;
    DeviceMajor dev_major{0};
    DeviceMinor dev_minor{0};
    std::string root;
    std::string mount_point;
    std::string fs_type;
    std::string source;

    // Derived properties.
    bool pruned_due_to_fs_type{false};
    bool pruned_due_to_path{false};
    bool to_remove{false};
};

class BindMount : public Singleton<BindMount>
{
    friend Singleton<BindMount>;

public:
    constexpr static const char *MOUNTINFO_PATH = "/proc/self/mountinfo";

private:
    using MountEntries = std::multimap<std::pair<DeviceMajor, DeviceMinor>, Mount>;

public:
    explicit BindMount(ConfigParserPtr conf, const std::string &mountinfo_path = MOUNTINFO_PATH) noexcept;
    bool is_bind_mount(const std::string& path) noexcept;

private: // NOLINT(readability-redundant-access-specifiers)
    void rebuild_bind_mount_paths() noexcept;

    bool read_mount_entry(FileWrapper& file, Mount& mount_entry) noexcept;

    std::string read_mount_line(FileWrapper& file) noexcept;

    std::optional<BindMount::MountEntries> read_mount_entries() noexcept;

private: // NOLINT(readability-redundant-access-specifiers)
    FileWrapper _mountinfo;
    std::mutex _mutex;

    /* Known bind mount paths */
    std::vector<std::string> _bind_mount_paths;

    /* Configuration */
    ConfigParserPtr _conf;
};

} // namespace SymFind
