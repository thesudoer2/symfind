#include <symfind/filesystem/MemoryMapFile.h>

#include <cstddef>
#include <cstring>

#include <format>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <symfind/utils/Expected.h>
#include <symfind/filesystem/FileWrapper.h>

namespace SymFind
{

MappedFile::MappedFile() noexcept = default;

MappedFile::~MappedFile() noexcept
{
    close();
}

bool MappedFile::open(const std::string &path, std::string *err_msg) noexcept
{
    close();

    const auto fail = [&](FileWrapper::Errno_t error) {
        _last_errno = error;
        SET_ERR_MSG(err_msg, std::format("{}: {}", std::strerror(error), path));
        close();
        return false;
    };
    if (!_db_file.open(path, "r"))
    {
        return fail(_db_file.get_errno());
    }

    // Read file size
    auto size_ex = FileWrapper::get_file_size(_db_file);
    if (!size_ex.has_value())
    {
        return fail(size_ex.error());
    }
    _size = size_ex.value();

    // Read file descriptor
    auto fd_ex = _db_file.get_fd();
    if (!fd_ex.has_value())
    {
        return fail(fd_ex.error());
    }
    int fd = fd_ex.value(); // NOLINT

    // Memory map the file
    void *ptr = ::mmap(nullptr, _size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (ptr == MAP_FAILED)
    {
        return fail(errno);
    }
    _data = static_cast<const std::byte *>(ptr);

    _last_errno = 0;
    return true;
}

const std::byte *MappedFile::data() const
{
    return _data;
}

std::size_t MappedFile::size() const
{
    return _size;
}

void MappedFile::close() noexcept
{
    if (_data != nullptr)
    {
        ::munmap(const_cast<std::byte *>(_data), _size); // NOLINT
        _data = nullptr;
    }

    _size = 0;
    _db_file.close();
}

bool MappedFile::operator!() const noexcept
{
    return _data == nullptr;
}

bool MappedFile::operator!=(bool com_val) const noexcept
{
    return (_data != nullptr) != com_val;
}

MappedFile::operator bool() const noexcept
{
    return _data != nullptr;
}

FileWrapper::Errno_t MappedFile::get_errno() const noexcept
{
    return _last_errno;
}

} // namespace SymFind
