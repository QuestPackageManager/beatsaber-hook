#pragma once

#include "api.hpp"

#include <span>
#include <unordered_map>

namespace i2c::detail {
    // Exported for test-beatsaber-hook
    BS_HOOK_EXPORT std::unordered_multimap<Il2CppClass*, Il2CppGenericClass*> build_generics_map(std::span<Il2CppGenericClass* const> generics);
}
