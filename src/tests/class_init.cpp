#include "types.hpp"
#include "tests.hpp"

TEST(manual_class_initialization) {
    using namespace i2c;
    functions::initialize();

    // Give a private copy its own .cctor so a failure cannot poison System.Object.
    auto klass = *functions::defaults->object_class;
    klass.has_cctor = true;
    klass.cctor_started = 0;
    klass.cctor_finished_or_no_cctor = 0;
    MethodInfo cctor{};
    cctor.name = ".cctor";
    cctor.klass = &klass;
    cctor.flags = METHOD_ATTRIBUTE_STATIC | METHOD_ATTRIBUTE_SPECIAL_NAME;
    cctor.return_type = &functions::defaults->void_class->byval_arg;
    MethodInfo const* method = &cctor;
    klass.methods = &method;
    klass.method_count = 1;

    static int calls;
    calls = 0;
    cctor.invoker_method = [](Il2CppMethodPointer, MethodInfo const*, void*, void**, void*) {
        ++calls;
        functions::raise_exception(functions::get_exception_argument_null("test"));
    };
    on_scope_exit cleanup([&] {
        if (klass.initializationExceptionGCHandle) functions::gchandle_free(klass.initializationExceptionGCHandle);
    });
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (auto unexpected = create_manual(&klass)) {
            gc_free_specific(*unexpected);
            LOG_FAIL("Failed type initialization produced a manual instance");
            return;
        }
    }
    if (calls != 1 || !klass.initializationExceptionGCHandle || klass.cctor_finished_or_no_cctor) {
        LOG_FAIL("IL2CPP did not retain the first initialization failure");
        return;
    }
    auto instance = create_manual(functions::defaults->object_class);
    if (!instance) {
        LOG_FAIL("Could not manually create System.Object: {}", instance.error());
        return;
    }
    gc_free_specific(*instance);
    LOG_OK("Manual creation preserves repeated initialization failures and success");
}
