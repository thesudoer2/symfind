#pragma once

#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace SymFind::Test
{

class Directory
{
public:
    Directory()
    {
        auto name = (std::filesystem::temp_directory_path() / "symfind-test-XXXXXX").string();
        if (mkdtemp(name.data()) == nullptr)
        {
            throw std::runtime_error("Unable to create a temporary test directory");
        }
        path = std::move(name);
    }

    ~Directory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

    Directory(const Directory &) = delete;
    Directory &operator=(const Directory &) = delete;

    std::filesystem::path path;
};

} // namespace SymFind::Test
