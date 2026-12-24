#include "members.hpp"
#include "tests.hpp"

TEST(manual_ctor_ownership) {
    using namespace i2c;
    functions::initialize();
    auto* klass = functions::defaults->object_class;
    if (!functions::has_gc_funcs) {
        LOG_FAIL("Manual allocation test requires the fixed allocator");
        return;
    }

    // Count fixed blocks during this serial test.
    static auto allocate = functions::GarbageCollector_AllocateFixed;
    static auto release = functions::GC_free;
    static int allocations, frees;
    allocations = frees = 0;
    on_scope_exit restore([] {
        functions::GarbageCollector_AllocateFixed = allocate;
        functions::GC_free = release;
    });
    functions::GarbageCollector_AllocateFixed = [](size_t size, void* desc) {
        ++allocations;
        return allocate(size, desc);
    };
    functions::GC_free = [](void* ptr) {
        ++frees;
        release(ptr);
    };

    if (new_ctor<true, true>(klass, 1)) {
        LOG_FAIL("Missing constructor returned an instance");
        return;
    }
    try {
        new_ctor<false, true>(klass, 1);
        LOG_FAIL("Missing constructor did not throw");
        return;
    } catch (trace_exception const&) {}
    if (allocations || frees) {
        LOG_FAIL("Missing constructor allocated a manual instance");
        return;
    }

    auto instance = new_ctor<true, true>(klass);
    if (!instance || allocations != 1 || frees) {
        LOG_FAIL("Manual construction did not return a caller-owned instance");
        return;
    }
    gc_free_specific(*instance);
    if (frees != 1) {
        LOG_FAIL("Explicit free did not release the manual instance");
        return;
    }
    // The method cache retains these addresses. Only change private copies.
    static auto copy = *klass;
    static auto ctor = *find_method(klass, {".ctor", 0});
    static MethodInfo const* method = &ctor;
    static void* published;
    copy.methods = &method;
    copy.method_count = 1;
    ctor.klass = &copy;
    ctor.invoker_method = [](Il2CppMethodPointer, MethodInfo const*, void* self, void**, void*) {
        published = self;
        functions::raise_exception(functions::get_exception_argument_null("test"));
    };

    for (bool capture : {true, false}) {
        published = nullptr;
        int before = frees;
        try {
            if (capture) {
                if (new_ctor<true, true>(&copy)) {
                    LOG_FAIL("Throwing constructor returned an instance");
                    return;
                }
            } else {
                new_ctor<false, true>(&copy);
                LOG_FAIL("Constructor exception did not reach the caller");
                return;
            }
        } catch (trace_exception const&) {
            if (capture) throw;
        }
        if (!published || frees != before) {
            LOG_FAIL("Throwing constructor lost the published manual instance");
            return;
        }
        gc_free_specific(published);
    }
    LOG_OK("Manual construction skips allocation on lookup failure and preserves published instances on throw");
}
