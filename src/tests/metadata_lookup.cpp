#include "api.hpp"
#include "../metadata_lookup.hpp"
#include "tests.hpp"

TEST(metadata_address_resolution) {
    i2c::functions::initialize();
    uint32_t target{};
    std::optional<std::tuple<uint32_t*, int, uint32_t*>> match;
    if (i2c::detail::metadata_address(match)) {
        LOG_FAIL("An absent metadata match yielded an address");
        return;
    }
    match.emplace(&target, 0, nullptr);
    if (i2c::detail::metadata_address(match)) {
        LOG_FAIL("A null metadata destination yielded an address");
        return;
    }
    std::get<2>(*match) = &target;
    if (i2c::detail::metadata_address(match) != &target || !i2c::functions::defaults ||
        !i2c::functions::Assembly_GetAllAssemblies()) {
        LOG_FAIL("Metadata resolution failed for a valid match or the running game");
        return;
    }
    LOG_OK("Metadata lookup handles absent, null and resolved destinations");
}
