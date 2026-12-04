#pragma once

#include "api.hpp"

#include <span>
#include <unordered_map>

namespace i2c::detail {
    std::unordered_multimap<Il2CppClass*, Il2CppGenericClass*> build_generics_map(std::span<Il2CppGenericClass* const> generics);
}
