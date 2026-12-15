#include "../generics-map.hpp"
#include "tests.hpp"
#include "types.hpp"

#include <algorithm>

TEST(constructed_generic_map) {
    using namespace i2c::functions;
    initialize();
    auto* definition = class_from_name(get_corlib(), "System.Collections.Generic", "List`1");
    auto constructed = definition ? i2c::try_make_generic(definition, {defaults->int32_class})
                                  : i2c::result<Il2CppClass*>(std::unexpect, "List`1 definition not found");
    auto* closed = constructed ? *constructed : nullptr;
    if (!closed || closed == definition || !closed->generic_class || closed->generic_class->cached_class != closed) {
        LOG_FAIL("Could not construct List<int> from List<T>: {}", constructed ? "not a distinct generic class" : constructed.error());
        return;
    }

    CheckS_GlobalMetadata();
    auto* registration = s_Il2CppMetadataRegistration;
    auto live = i2c::detail::build_generics_map({registration->genericClasses, static_cast<size_t>(registration->genericClassesCount)});
    auto [first, last] = live.equal_range(definition);
    if (std::none_of(first, last, [&](auto const& entry) { return entry.second == closed->generic_class; }) || live.contains(closed)) {
        LOG_FAIL("Registered List<int> was not grouped exclusively under List<T>");
        return;
    }
    LOG_OK("Registered List<int> maps to List<T> in the live generic table ({} entries)", live.size());

    // Keep the runtime's cache intact while exercising an unmaterialized registration.
    auto uncached = *closed->generic_class;
    uncached.cached_class = nullptr;
    Il2CppGenericClass missing_definition{};
    Il2CppGenericClass* entries[]{&uncached, nullptr, &missing_definition};
    auto edge_cases = i2c::detail::build_generics_map(entries);
    auto entry = edge_cases.find(definition);
    if (edge_cases.size() != 1 || entry == edge_cases.end() || entry->second != &uncached || uncached.cached_class) {
        LOG_FAIL("Uncached or missing generic definitions were mapped incorrectly");
        return;
    }
    LOG_OK("Uncached List<int> maps to List<T> without populating its cache; missing definitions are skipped");
}
