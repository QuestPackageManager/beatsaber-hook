#include "find.hpp"
#include "tests.hpp"

TEST(vtable_missing_metadata) {
    using namespace i2c;
    functions::initialize();
    auto* object = functions::defaults->object_class;
    auto* method = functions::class_get_method_from_name(object, "ToString", 0);
    if (!method || find_method(object, {object, method->slot}) != method) {
        LOG_FAIL("Could not resolve System.Object.ToString through its vtable");
        return;
    }

    // Provide an empty entry without changing the runtime's System.Object metadata.
    alignas(Il2CppClass) std::byte storage[sizeof(Il2CppClass) + sizeof(VirtualInvokeData)]{};
    auto* empty = new (storage) Il2CppClass{};
    empty->initialized_and_no_error = true;
    empty->vtable_count = 1;
    if (find_method(object, {find_class_info(nullptr), 0}) || find_method(empty, {object, 0}) ||
        find_method(object, {object, -1}) || find_method(object, {object, object->vtable_count})) {
        LOG_FAIL("Invalid vtable lookup returned a method");
        return;
    }
    LOG_OK("Vtable lookup accepts valid methods and rejects absent metadata");
}
