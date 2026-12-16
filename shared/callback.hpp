#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <string_view>
#include <typeinfo>
#include <unordered_set>

namespace detail {
    template <template <typename...> typename C, typename T>
    concept valid_container = requires(C<T> container, T item) {
        container.erase(item);
        container.emplace(item);
        container.clear();
        container.begin();
        container.end();
        container.size();
    };

    // Full identity for a callback target: preserves the entire member-function pointer
    // representation (e.g. 16 bytes on ARM64 Itanium ABI: address/vtable offset + this-adjustment)
    // and distinguishes virtual member pointers from different classes that share a vtable slot.
    struct func_identity {
        static constexpr std::size_t max_bytes = sizeof(void (func_identity::*)());

        enum class kind_t : std::uint8_t {
            free_func,
            member_func,
            callable,
        };

        kind_t kind = kind_t::free_func;
        std::array<std::byte, max_bytes> bytes{};
        std::type_info const* type = nullptr;

        template <typename F>
        static func_identity make(kind_t kind, F const& value, std::type_info const* type = nullptr) noexcept {
            static_assert(sizeof(F) <= max_bytes);
            func_identity id{};
            id.kind = kind;
            std::memcpy(id.bytes.data(), &value, sizeof(F));
            id.type = type;
            return id;
        }

        bool operator==(func_identity const& other) const noexcept {
            if (kind != other.kind || bytes != other.bytes) {
                return false;
            }
            if (type == other.type) {
                return true;
            }
            return type != nullptr && other.type != nullptr && *type == *other.type;
        }

        bool operator<(func_identity const& other) const noexcept {
            if (kind != other.kind) {
                return kind < other.kind;
            }
            if (bytes != other.bytes) {
                return bytes < other.bytes;
            }
            if (type == other.type) {
                return false;
            }
            if (type == nullptr) {
                return true;
            }
            if (other.type == nullptr) {
                return false;
            }
            if (*type == *other.type) {
                return false;
            }
            return type->before(*other.type);
        }
    };

    template <typename T>
    struct abstract_func;

    template <typename R, typename... TArgs>
    struct abstract_func<R(TArgs...)> {
        virtual ~abstract_func() = default;

        virtual void* instance() const = 0;
        virtual func_identity id() const = 0;

        virtual R operator()(TArgs... args) const noexcept = 0;
    };

    template <typename T>
    struct func_wrapper;

    template <typename R, typename... TArgs>
    struct func_wrapper<R (*)(TArgs...)> : abstract_func<R(TArgs...)> {
        func_wrapper(auto&& f) : held(std::forward<decltype(f)>(f)) {}

        void* instance() const override { return nullptr; }
        func_identity id() const override { return func_identity::make(func_identity::kind_t::free_func, held); }

        R operator()(TArgs... args) const noexcept override {
            if constexpr (std::is_void_v<R>) {
                held(args...);
            } else {
                return held(args...);
            }
        }

        R (*held)(TArgs...);
    };

    template <typename R, typename T, typename... TArgs>
    struct func_wrapper<R (T::*)(TArgs...)> : abstract_func<R(TArgs...)> {
        func_wrapper(auto&& f, T* inst) : held(std::forward<decltype(f)>(f)), _instance(inst) {}

        void* instance() const override { return _instance; }
        func_identity id() const override {
            return func_identity::make(func_identity::kind_t::member_func, held, &typeid(decltype(held)));
        }

        R operator()(TArgs... args) const noexcept override {
            if constexpr (std::is_void_v<R>) {
                (_instance->*held)(args...);
            } else {
                return (_instance->*held)(args...);
            }
        }

        R (T::*held)(TArgs...);
        T* _instance;
    };

    // Arbitrary callables cannot be compared, so each wrapper is its own identity.
    // Copies of the owning thin_virtual_layer share the wrapper and so compare equal,
    // which lets a retained callback be removed later.
    template <typename R, typename... TArgs>
    struct func_wrapper<std::function<R(TArgs...)>> : abstract_func<R(TArgs...)> {
        func_wrapper(std::function<R(TArgs...)> f) : held(std::move(f)) {}

        void* instance() const override { return nullptr; }
        func_identity id() const override {
            void const* self = this;
            return func_identity::make(func_identity::kind_t::callable, self);
        }

        R operator()(TArgs... args) const noexcept override {
            if constexpr (std::is_void_v<R>) {
                held(args...);
            } else {
                return held(args...);
            }
        }

        std::function<R(TArgs...)> const held;
    };

    template <typename R, typename... TArgs>
    bool operator==(abstract_func<R(TArgs...)> const& a, abstract_func<R(TArgs...)> const& b) noexcept {
        return a.instance() == b.instance() && a.id() == b.id();
    }

    // Must order by everything operator== compares, so std::set keeps one member
    // function subscribed on several instances.
    template <typename R, typename... TArgs>
    bool operator<(abstract_func<R(TArgs...)> const& a, abstract_func<R(TArgs...)> const& b) noexcept {
        auto const a_id = a.id();
        auto const b_id = b.id();
        if (a_id != b_id) {
            return a_id < b_id;
        }
        return std::less<void*>{}(a.instance(), b.instance());
    }

    template <typename T>
    struct thin_virtual_layer;

    template <typename R, typename... TArgs>
    struct thin_virtual_layer<R(TArgs...)> {
        thin_virtual_layer(R (*ptr)(TArgs...)) : func(new func_wrapper<R (*)(TArgs...)>(ptr)) {}
        template <typename T>
        thin_virtual_layer(R (T::*f)(TArgs...), T* inst) : func(new func_wrapper<R (T::*)(TArgs...)>(std::move(f), inst)) {}
        template <typename F>
        requires(!std::is_same_v<std::remove_cvref_t<F>, thin_virtual_layer>)
        thin_virtual_layer(F&& f) : func(new func_wrapper<std::function<R(TArgs...)>>(std::forward<F>(f))) {}

        void* instance() const { return func->instance(); }
        func_identity id() const { return func->id(); }

        R operator()(TArgs... args) const noexcept {
            if constexpr (std::is_void_v<R>) {
                (*func)(args...);
            } else {
                return (*func)(args...);
            }
        }

        bool operator==(thin_virtual_layer<R(TArgs...)> const& other) const { return *func == *other.func; }
        bool operator<(thin_virtual_layer<R(TArgs...)> const& other) const { return *func < *other.func; }

        friend struct std::hash<thin_virtual_layer<R(TArgs...)>>;

       private:
        std::shared_ptr<abstract_func<R(TArgs...)>> func;
    };
}

template <>
struct std::hash<detail::func_identity> {
    size_t operator()(detail::func_identity const& id) const noexcept {
        size_t seed = std::hash<std::uint8_t>{}(static_cast<std::uint8_t>(id.kind));
        auto combine = [&seed](size_t value) noexcept { seed ^= value + 0x9e3779b9 + (seed << 6) + (seed >> 2); };
        combine(std::hash<std::string_view>{}(std::string_view(reinterpret_cast<char const*>(id.bytes.data()), id.bytes.size())));
        if (id.type != nullptr) {
            combine(id.type->hash_code());
        }
        return seed;
    }
};

template <typename R, typename... TArgs>
struct std::hash<detail::abstract_func<R(TArgs...)>> {
    size_t operator()(detail::abstract_func<R(TArgs...)> const& obj) const noexcept {
        auto seed = std::hash<void*>{}(obj.instance());
        auto const id_hash = std::hash<detail::func_identity>{}(obj.id());
        return seed ^ (id_hash + 0x9e3779b9 + (seed << 6) + (seed >> 2));
    }
};

template <typename R, typename... TArgs>
struct std::hash<detail::thin_virtual_layer<R(TArgs...)>> {
    size_t operator()(detail::thin_virtual_layer<R(TArgs...)> const& obj) const noexcept {
        return std::hash<detail::abstract_func<R(TArgs...)>>{}(*obj.func);
    }
};

// TODO: Make a version of this for C# delegates?
// TODO: Also require the function type to be invokable and all that
template <template <typename...> typename C, typename... TArgs>
requires(detail::valid_container<C, detail::thin_virtual_layer<void(TArgs...)>>)
struct basic_event_callback {
    using callback_t = detail::thin_virtual_layer<void(TArgs...)>;

    void invoke(TArgs... args) const {
#ifndef NO_EVENT_CALLBACK_INVOKE_SAFETY
        // copy the callbacks so an unsubscribe during invoke of the container doesn't cause UB
        auto to_invoke = callbacks;
#else
        auto& to_invoke = callbacks;
#endif
        for (auto& callback : to_invoke) {
            callback(args...);
        }
    }

    auto size() const { return callbacks.size(); }
    void clear() { callbacks.clear(); }

    // The instance provide here should have lifetime > calls to invoke.
    // If the provided instance dies before this instance, or before invoke is called, invoke will crash.
    template <typename T>
    void add(void (T::*callback)(TArgs...), T* inst) {
        callbacks.emplace(callback, inst);
    }
    void add(callback_t callback) { callbacks.emplace(std::move(callback)); }

    template <typename T>
    void remove(void (T::*callback)(TArgs...)) noexcept {
        // Removal of member functions is expensive because we need to remove all member functions regardless of instance
        auto const target_id = detail::func_identity::make(detail::func_identity::kind_t::member_func, callback, &typeid(decltype(callback)));
        for (auto itr = callbacks.begin(); itr != callbacks.end();) {
            if (itr->id() == target_id) {
                itr = callbacks.erase(itr);
            } else {
                ++itr;
            }
        }
    }
    void remove(callback_t callback) { callbacks.erase(callback); }

    basic_event_callback& operator+=(callback_t callback) {
        add(std::move(callback));
        return *this;
    }
    basic_event_callback& operator-=(callback_t callback) {
        remove(std::move(callback));
        return *this;
    }

   private:
    C<callback_t> callbacks;
};

// Good default for most
template <typename... TArgs>
using event_callback = basic_event_callback<std::set, TArgs...>;

template <typename... TArgs>
using unordered_event_callback = basic_event_callback<std::unordered_set, TArgs...>;
