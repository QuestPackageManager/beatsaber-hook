#pragma once

#include "api.hpp"

#include <mutex>
#include <unordered_map>

namespace i2c::detail {
    // Private to libbeatsaber-hook. Only manually owned objects have entries.
    inline std::mutex manual_mutex;
    inline std::unordered_map<void*, Il2CppGCHandle> manual_handles;
}
