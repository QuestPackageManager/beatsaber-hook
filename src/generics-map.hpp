#pragma once

#include "api.hpp"

#include <span>
#include <unordered_map>

namespace i2c::detail {
    inline std::unordered_multimap<Il2CppClass*, Il2CppGenericClass*> build_generics_map(std::span<Il2CppGenericClass* const> generics) {
        std::unordered_multimap<Il2CppClass*, Il2CppGenericClass*> class_to_generic;
        int uncached_class_count = 0;
        for (auto* gen_class : generics) {
            if (!gen_class) {
                continue;
            }
            if (!gen_class->cached_class) {
                uncached_class_count++;
            }
            if (!gen_class->type) {
                continue;
            }
            if (auto* definition = functions::class_from_il2cpp_type(gen_class->type)) {
                class_to_generic.emplace(definition, gen_class);
            }
        }
        i2c::logger.debug("Uncached generic classes: {} of {}", uncached_class_count, generics.size());
        return class_to_generic;
    }
}
