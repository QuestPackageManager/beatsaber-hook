#pragma once

#include "api.hpp"
#include "config.hpp"
#include "types.hpp"

#include <future>

namespace i2c::threading {
    static inline thread_local JNIEnv* env;
    static inline int current_thread_id() noexcept {
        return gettid();
    }

    /// @brief gets whether the current thread is attached to il2cpp
    /// @return true for attached, false for not attached
    static inline bool is_thread_attached() noexcept {
        functions::initialize();
        return functions::thread_current() != nullptr;
    }

    static inline Il2CppThread* attach_thread() noexcept {
        logger.info("Attaching thread {}", current_thread_id());
        functions::initialize();
        // il2cpp attach
        auto domain = functions::domain_get();
        auto thread = functions::thread_attach(domain);
        // jvm attach
        modloader_jvm->AttachCurrentThread(&env, nullptr);
        return thread;
    }

    static inline void detach_thread(Il2CppThread* thread) noexcept {
        logger.info("Detaching thread {}", current_thread_id());
        // il2cpp detach
        functions::initialize();
        functions::thread_detach(thread);
        // jvm detach
        modloader_jvm->DetachCurrentThread();
        env = nullptr;
    }

    template <typename F, typename... TArgs>
    requires(std::is_invocable_v<F, TArgs...>)
    static inline std::invoke_result_t<F, TArgs...> attached_invoke(F&& func, TArgs&&... args) {
        auto thread = attach_thread();
        // helper to detach thread on out of scope
        on_scope_exit on_exit([&thread]() { detach_thread(thread); });

        return std::invoke(std::forward<F>(func), std::forward<TArgs>(args)...);
    }

    template <typename F, typename... TArgs>
    requires(std::is_invocable_v<F, TArgs...>)
    static inline std::invoke_result_t<F, TArgs...> il2cpp_async_internal(F&& func, TArgs&&... args) {
        if (is_thread_attached()) {
            return std::invoke(std::forward<F>(func), std::forward<TArgs>(args)...);
        } else {
            return attached_invoke(std::forward<F>(func), std::forward<TArgs>(args)...);
        }
    }
}
struct il2cpp_thread : public std::thread {
    /// @brief Creates a thread that automatically will register with il2cpp and deregister once it exits.
    /// Ensure your arguments live longer than the thread, if they're by reference!
    /// @param pred The predicate to use for the thread
    /// @param args The arguments to pass to the thread (& predicate)
    /// @return created thread, which is the same as you creating a default one
    template <typename F, typename... TArgs>
    requires(std::is_invocable_v<std::decay_t<F>, std::decay_t<TArgs>...>)
    explicit il2cpp_thread(F&& pred, TArgs&&... args) :
        std::thread(&i2c::threading::attached_invoke<std::decay_t<F>, std::decay_t<TArgs>...>, std::forward<F>(pred), std::forward<TArgs>(args)...) {}

    // Default move ctor
    il2cpp_thread(il2cpp_thread&&) = default;

    // If joinable and destructed, join
    ~il2cpp_thread() {
        if (joinable()) {
            join();
        }
    }
};

template <typename F, typename... TArgs>
requires(std::is_invocable_v<std::decay_t<F>, std::decay_t<TArgs>...>)
inline std::future<std::invoke_result_t<std::decay_t<F>, std::decay_t<TArgs>...>> il2cpp_async(std::launch policy, F&& func, TArgs&&... args) {
    auto thread_func = &i2c::threading::il2cpp_async_internal<std::decay_t<F>, std::decay_t<TArgs>...>;
    return std::async<decltype(thread_func), F, TArgs...>(policy, std::move(thread_func), std::forward<F>(func), std::forward<TArgs>(args)...);
}

template <typename F, typename... TArgs>
requires(std::is_invocable_v<std::decay_t<F>, std::decay_t<TArgs>...>)
inline std::future<std::invoke_result_t<std::decay_t<F>, std::decay_t<TArgs>...>> il2cpp_async(F&& func, TArgs&&... args) {
    return il2cpp_async<F, TArgs...>(std::launch::any, std::forward<F>(func), std::forward<TArgs>(args)...);
}
