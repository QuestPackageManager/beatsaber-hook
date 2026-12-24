#include "threading.hpp"

#include "tests.hpp"

TEST(basic) {
    LOG_OK("Starting il2cpp_thread basic test");

    bool thread_ran = false;

    il2cpp_thread t([&]() { thread_ran = true; });
    t.join();

    if (thread_ran) {
        LOG_OK("il2cpp_thread executed successfully");
    } else {
        LOG_FAIL("il2cpp_thread did not execute");
    }
}

TEST(with_args) {
    LOG_OK("Starting il2cpp_thread with args test");

    il2cpp_thread t([](int a, int b) { LOG_OK("il2cpp_thread with args got: {}, {}", a, b); }, 5, 10);
    t.join();

    LOG_OK("il2cpp_thread with args completed");
}

TEST(named_thread_arguments) {
    int input = 21;
    int observed = 0;
    auto record = [&](int value) { observed = value; };
    il2cpp_thread worker(record, input);
    worker.join();

    auto twice = [](int value) { return value * 2; };
    auto copy = il2cpp_async(std::launch::deferred, twice, input);
    auto increment = [](int& value) { ++value; };
    auto reference = il2cpp_async(increment, std::ref(input));
    reference.get();
    if (observed != 21 || input != 22 || copy.get() != 42) {
        LOG_FAIL("Named thread arguments lost copy or reference semantics");
        return;
    }
    LOG_OK("Named thread arguments preserve copies and explicit references");
}

TEST(async_basic) {
    LOG_OK("Starting il2cpp_async basic test");

    auto future = il2cpp_async([]() { return 42; });

    auto result = future.get();
    if (result == 42) {
        LOG_OK("il2cpp_async returned correct value: {}", result);
    } else {
        LOG_FAIL("il2cpp_async returned incorrect value: {}", result);
    }
}

TEST(async_with_args) {
    LOG_OK("Starting il2cpp_async with args test");

    auto future = il2cpp_async([](int a, int b) { return a * b; }, 6, 7);

    auto result = future.get();
    if (result == 42) {
        LOG_OK("il2cpp_async with args returned correct value: {}", result);
    } else {
        LOG_FAIL("il2cpp_async with args returned incorrect value: {}", result);
    }
}

// Test il2cpp_async with exception handling
TEST(async_exception) {
    LOG_OK("Starting il2cpp_async exception test");

    auto future = il2cpp_async([]() {
        throw std::runtime_error("Test exception");
        return 0;
    });

    try {
        auto result = future.get();
        LOG_FAIL("il2cpp_async should have thrown exception, but returned: {}", result);
    } catch (std::runtime_error const& e) {
        if (std::string(e.what()) == "Test exception") {
            LOG_OK("il2cpp_async correctly propagated exception: {}", e.what());
        } else {
            LOG_FAIL("il2cpp_async threw wrong exception: {}", e.what());
        }
    } catch (...) {
        LOG_FAIL("il2cpp_async threw unexpected exception type");
    }
}

TEST(thread_id) {
    LOG_OK("Starting il2cpp_thread thread id test");

    il2cpp_thread t([]() { LOG_OK("Thread ID in il2cpp_thread: {}", i2c::threading::current_thread_id()); });
    LOG_OK("Current thread ID in main thread: {}", i2c::threading::current_thread_id());
    t.join();

    LOG_OK("il2cpp_thread thread id test completed");
}

TEST(jni_env) {
    LOG_OK("Starting il2cpp_thread JNI env test");

    il2cpp_thread t([]() {
        if (i2c::threading::env) {
            LOG_OK("JNI env is set in il2cpp_thread: {}", fmt::ptr(i2c::threading::env));
        } else {
            LOG_FAIL("JNI env is null in il2cpp_thread");
        }
    });
    t.join();

    LOG_OK("il2cpp_thread JNI env test completed");
}

// Test thread id in il2cpp_async
TEST(async_thread_id) {
    LOG_OK("Starting il2cpp_async thread id test");

    auto future = il2cpp_async([]() {
        int tid = i2c::threading::current_thread_id();
        return tid;
    });
    LOG_OK("Thread ID in il2cpp_async: {}", future.get());
}

// Ensure deferred il2cpp_async preserves attachment on already-attached threads and attaches/detaches unattached native threads cleanly.
TEST(async_deferred_preserves_attachment) {
    LOG_OK("Starting il2cpp_async deferred attachment preservation test");

    if (!i2c::threading::is_thread_attached()) {
        LOG_FAIL("Main thread should report as attached to il2cpp");
    }

    // Already-attached thread: deferred async must not detach the caller.
    bool attached_before = false;
    bool attached_inside = false;
    bool attached_after = false;
    bool same_thread_ptr = false;
    int deferred_val = 0;

    il2cpp_thread attached_worker([&]() {
        attached_before = i2c::threading::is_thread_attached();
        auto* thread_before = i2c::functions::thread_current();
        auto fut = il2cpp_async(std::launch::deferred, [&]() {
            attached_inside = i2c::threading::is_thread_attached();
            return 1337;
        });
        deferred_val = fut.get();
        attached_after = i2c::threading::is_thread_attached();
        same_thread_ptr = (thread_before != nullptr && i2c::functions::thread_current() == thread_before);
    });
    attached_worker.join();

    if (attached_before && attached_inside && attached_after && same_thread_ptr && deferred_val == 1337) {
        LOG_OK("Deferred il2cpp_async on attached thread preserved attachment");
    } else {
        LOG_FAIL(
            "Deferred il2cpp_async on attached thread failed (before={}, inside={}, after={}, same_ptr={}, val={})",
            attached_before,
            attached_inside,
            attached_after,
            same_thread_ptr,
            deferred_val
        );
    }

    // Unattached native thread: deferred async must attach for the call and detach afterwards.
    bool raw_before = true;
    bool raw_inside = false;
    bool raw_after = true;
    int raw_val = 0;

    std::thread raw_worker([&]() {
        raw_before = i2c::threading::is_thread_attached();
        auto fut = il2cpp_async(std::launch::deferred, [&]() {
            raw_inside = i2c::threading::is_thread_attached();
            return 7331;
        });
        raw_val = fut.get();
        raw_after = i2c::threading::is_thread_attached();
    });
    raw_worker.join();

    if (!raw_before && raw_inside && !raw_after && raw_val == 7331) {
        LOG_OK("Deferred il2cpp_async on unattached thread attached and detached cleanly");
    } else {
        LOG_FAIL(
            "Deferred il2cpp_async on unattached thread failed (before={}, inside={}, after={}, val={})",
            raw_before,
            raw_inside,
            raw_after,
            raw_val
        );
    }
}
