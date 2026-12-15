#include <symfind/database/DatabaseWriter.h>

#include <cstring>
#include <format>
#include <limits>

namespace SymFind
{

bool DatabaseWriter::write_database_buffer(DatabaseWriter &db,
                                           const void *buf,
                                           size_t len,
                                           FileWrapper::Offset_t &offset,
                                           std::string *err_msg) noexcept
{
    if (!db._db_file)
    {
        SET_ERR_MSG(err_msg, "database write failed: database not open!");
        return false;
    }

    if (len > std::numeric_limits<FileWrapper::Offset_t>::max() - offset)
    {
        SET_ERR_MSG(err_msg, "database write failed: database exceeds the format's offset limit");
        return false;
    }

    try
    {
        bool write_res = FileWrapper::write(db._db_file, buf, len, offset);
        if (!write_res)
        {
            SET_ERR_MSG(err_msg, std::strerror(db.get_errno()));
            return false;
        }
        offset += static_cast<FileWrapper::Offset_t>(len);

        return true;
    }
    catch (const std::exception &ex)
    {
        SET_ERR_MSG(err_msg, std::format("database write failed: {}", ex.what()));
    }
    catch (...)
    {
        SET_ERR_MSG(err_msg, "Something went wrong!");
    }

    return false;
}

} // namespace SymFind
