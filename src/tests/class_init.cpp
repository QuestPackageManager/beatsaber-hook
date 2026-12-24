#include "types.hpp"
#include "tests.hpp"

TEST(manual_class_initialization) {
    using namespace i2c;
    functions::initialize();
    auto* klass = functions::defaults->object_class;
    // Simulate the embedding API's null result after a throwing .cctor.
    // Do not deliberately poison a real class in the running game.
    {
        auto original = functions::object_new;
        on_scope_exit restore([original] { functions::object_new = original; });
        functions::object_new = [](Il2CppClass const*) -> Il2CppObject* { return nullptr; };
        for (int attempt = 0; attempt < 2; ++attempt) {
            if (auto unexpected = create_manual(klass)) {
                gc_free_specific(*unexpected);
                LOG_FAIL("Failed type initialization produced a manual instance");
                return;
            }
        }
    }
    auto instance = create_manual(klass);
    if (!instance) {
        LOG_FAIL("Could not manually create System.Object: {}", instance.error());
        return;
    }
    bool correct = (*instance)->klass == klass;
    gc_free_specific(*instance);
    if (!correct) {
        LOG_FAIL("Manual instance has the wrong class");
        return;
    }
    LOG_OK("Manual creation preserves repeated initialization failures and success");
}
