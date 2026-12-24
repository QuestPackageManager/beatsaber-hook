#include "members.hpp"
#include "tests.hpp"

namespace {
    // Count manual releases in the serial test. Support both the fixed
    // allocator and the handle-backed implementation of create_manual.
    int releases;
    decltype(i2c::functions::GC_free) free_block;
    decltype(i2c::functions::gchandle_free) free_handle;
}

TEST(manual_ctor_ownership) {
    using namespace i2c;
    functions::initialize();
    releases = 0;
    free_block = functions::GC_free;
    free_handle = functions::gchandle_free;
    on_scope_exit restore([] {
        functions::GC_free = free_block;
        functions::gchandle_free = free_handle;
    });
    functions::GC_free = [](void* block) { ++releases; free_block(block); };
    functions::gchandle_free = [](Il2CppGCHandle handle) { ++releases; free_handle(handle); };

    auto* klass = functions::defaults->object_class;
    // System.Object has no constructor accepting an integer.
    if (new_ctor<true, true>(klass, 1) || releases != 1) {
        LOG_FAIL("Manual result error did not release exactly one owner");
        return;
    }
    try {
        new_ctor<false, true>(klass, 1);
        LOG_FAIL("Missing manual constructor did not throw");
        return;
    } catch (trace_exception const&) {
        if (releases != 2) {
            LOG_FAIL("Manual exception did not release exactly one owner");
            return;
        }
    }
    auto instance = new_ctor<true, true>(klass);
    if (!instance) {
        LOG_FAIL("Manual System.Object constructor failed");
        return;
    }
    bool retained = releases == 2;
    gc_free_specific(*instance);
    if (!retained || releases != 3) {
        LOG_FAIL("Manual success did not transfer ownership exactly once");
        return;
    }
    LOG_OK("Manual constructor ownership balanced on success, error and throw");
}
