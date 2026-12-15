#pragma once

#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace SymFind
{

template <typename T>
class Singleton
{
public:
    using InstancePtr = std::shared_ptr<T>;

    /// Construct instance internally (can be called only once)
    template <typename... Args>
    static void init(Args &&...args)
    {
        std::lock_guard<std::mutex> lock(mutex());

        if (!instance_ptr())
        {
            instance_ptr().reset(new T(std::forward<Args>(args)...));
        }
    }

    /// Get the constructed instance as reference
    static T &getInstance()
    {
        return *getInstancePtr();
    }

    /// Get the instance as InstancePtr
    static InstancePtr getInstancePtr()
    {
        std::lock_guard<std::mutex> lock(mutex());

        if (!instance_ptr())
        {
            throw std::runtime_error("Singleton not initialized");
        }

        return instance_ptr();
    }

private:
    static std::mutex &mutex()
    {
        static std::mutex mut;
        return mut;
    }

    static InstancePtr &instance_ptr()
    {
        static InstancePtr ptr;
        return ptr;
    }
};

} // namespace SymFind
