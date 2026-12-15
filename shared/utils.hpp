#pragma once

#include "config.hpp"
#include "paper2_scotland2/backtrace.hpp"
#include "scotland2/loader.hpp"

#include <android/log.h>
#include <android/log_macros.h>

#include <concepts>
#include <expected>
#include <optional>
#include <ranges>
#include <string_view>
#include <thread>
#include <cxxabi.h>
#include <dlfcn.h>

namespace i2c {
    template <typename T>
    auto&& unwrap_optionals(T&& arg) noexcept {
        return arg;
    }
    template <typename T>
    auto&& unwrap_optionals(std::optional<T>&& arg) noexcept {
        return *arg;
    }
    template <typename T>
    auto&& unwrap_optionals(std::expected<T, std::string>&& arg) noexcept {
        if constexpr (std::is_void_v<T>) {
            return arg;
        } else {
            return *arg;
        }
    }

    template <typename... TArgs>
    BS_HOOK_NO_RETURN inline void safe_abort(Paper::FmtStrSrcLoc<TArgs...> fmt, TArgs&&... args) noexcept {
        // Make sure the message appears at least once in the log
        for (int i = 0; i < 5; i++) {
            usleep(100000L);  // 0.1s
            logger.critical(fmt, std::forward<TArgs>(args)...);
        }
        logger.Backtrace(512);
        Paper::Logger::WaitForFlush();
        usleep(100000L);  // 0.1s
        std::terminate();  // Cleans things up and then calls abort
    }

    BS_HOOK_NO_RETURN inline void safe_abort() noexcept {
        safe_abort("Aborting");
    }

    // from https://stackoverflow.com/questions/1055452/c-get-name-of-type-in-template#comment77016419_19123821 (https://ideone.com/sqFWir)
    template <typename T>
    std::string type_name() {
        std::string name = typeid(T).name();
#if defined(__clang__) || defined(__GNUG__)
        int status;
        char* demangled_name = abi::__cxa_demangle(name.c_str(), NULL, NULL, &status);
        if (status == 0) {
            name = demangled_name;
            std::free(demangled_name);
        }
#endif
        return name;
    }

    // From https://www.boost.org/doc/libs/1_55_0/doc/html/hash/reference.html#boost.hash_combine
    template <typename T>
    size_t hash_combine(T const& val, size_t seed = 0) {
        return seed ^ std::hash<T>{}(val) + 0x9e3779b9 + (seed << 6) + (seed >> 2);
    }
    template <typename... TArgs>
    size_t hash_combine(TArgs const&... vals) {
        size_t seed = 0;
        ((seed = hash_combine(vals, seed)), ...);
        return seed;
    }

    /// Helper type to run operator () on something once this variable goes out of scope
    template <typename F>
    requires(std::is_invocable_v<F>)
    struct on_scope_exit {
        inline on_scope_exit(F f) : f(f) {}
        inline ~on_scope_exit() { f(); }
        F f;
    };

    // Restores an existing stringstream to a newly created state.
    BS_HOOKS_EXPORT void reset_ss(std::stringstream& ss) noexcept;
    // Prints the given number of "tabs" as spaces to the given output stream.
    BS_HOOKS_EXPORT void tabs(std::ostream& os, int tabs, int spacesPerTab = 2) noexcept;

    // Whether U is ABI-equivalent to T: same representation, no value transformation, so a container of U
    // can be reinterpreted element-wise as a container of T. True by default only for identical types.
    // Wrapper types that just wrap a pointer/handle (e.g. StringW around Il2CppString*, ListW around
    // List_1<T>*) opt in by specializing this for their own (pointer, wrapper) pair. This intentionally
    // does NOT fall back to std::convertible_to, since that would also permit silently narrowing/reinterpreting
    // conversions between unrelated types (e.g. int -> float).
    template <typename U, typename T>
    struct abi_convertible : std::bool_constant<std::same_as<U, T>> {};

    // Also requires matching size as a sanity check against incorrect abi_convertible specializations:
    // an ABI-equivalent type can't actually have a different representation size.
    template <typename U, typename T>
    concept abi_convertible_to = abi_convertible<U, T>::value && sizeof(U) == sizeof(T);

    // Like a span, but can be implicitly constructed from brace-enclosed lists
    template <typename T>
    struct view : public std::span<T const> {
        view(std::initializer_list<T> init) : std::span<T const>(init) {}
        view(auto const& init)
        requires(abi_convertible_to<std::ranges::range_value_t<decltype(init)>, T>)
            : std::span<T const>({init.begin(), init.end()}) {}
    };

    // Allows literal strings as template parameters
    template <size_t N>
    struct str_lit {
        constexpr str_lit(char const (&str)[N]) { std::copy_n(str, N, data); }
        char data[N] = {};
    };

    struct no_logger {
        template <typename... TArgs>
        void debug(Paper::FmtStrSrcLoc<TArgs...> const&, TArgs&&...) const {}
        template <typename... TArgs>
        void info(Paper::FmtStrSrcLoc<TArgs...> const&, TArgs&&...) const {}
        template <typename... TArgs>
        void warn(Paper::FmtStrSrcLoc<TArgs...> const&, TArgs&&...) const {}
        template <typename... TArgs>
        void error(Paper::FmtStrSrcLoc<TArgs...> const&, TArgs&&...) const {}
        template <typename... TArgs>
        void critical(Paper::FmtStrSrcLoc<TArgs...> const&, TArgs&&...) const {}
    };

    template <typename T = void>
    using result = std::expected<T, std::string>;

    template <typename T, typename R = void>
    concept maybe_result = std::is_same_v<T, R> || std::is_same_v<T, result<R>>;

    template <typename T>
    struct remove_result {
        using type = T;
    };
    template <typename T>
    struct remove_result<result<T>> {
        using type = T;
    };

    template <typename T>
    using remove_result_t = remove_result<T>::type;

    template <typename T>
    constexpr bool is_result_v = !std::is_same_v<T, remove_result_t<T>>;

    template <typename T, typename R>
    using change_result_t = std::conditional_t<is_result_v<T>, result<R>, R>;
}

// function_ptr_t courtesy of DaNike
template <typename TRet, typename... TArgs>
using function_ptr_t = TRet (*)(TArgs...);

// Like function_ptr_t, but for an instance method
template <typename T, typename TRet, typename... TArgs>
using method_ptr_t = TRet (T::*)(TArgs...);

// Creates all directories for a provided file path
// Ex: /sdcard/Android/data/something/files/libs/
BS_HOOKS_EXPORT int mkpath(std::string_view file_path) noexcept;
// Reads all of the text of a file at the given filename. If the file does not exist, returns an empty string.
BS_HOOKS_EXPORT std::string readfile(std::string_view filename) noexcept;
// Reads all bytes from the provided file at the given filename. If the file does not exist, returns an empty vector.
BS_HOOKS_EXPORT std::vector<char> readbytes(std::string_view filename) noexcept;
// Writes all of the text to a file at the given filename. Returns true on success, false otherwise
BS_HOOKS_EXPORT bool writefile(std::string_view filename, std::string_view text) noexcept;
// Deletes a file at the given filename. Returns true on success, false otherwise
BS_HOOKS_EXPORT bool deletefile(std::string_view filename) noexcept;
// Returns if a file exists and can be written to / read from
BS_HOOKS_EXPORT bool fileexists(std::string_view filename) noexcept;
// Returns if a directory exists and can be written to / read from
BS_HOOKS_EXPORT bool direxists(std::string_view dirname) noexcept;

/// @brief Returns a path to the persistent data directory for ID.
/// @param id The id to find a path for.
/// @return The path to the directory.
BS_HOOKS_EXPORT std::string get_data_dir(std::string_view id) noexcept;

/// @brief Returns a path to the persistent data directory for the provided const ModInfo&.
/// @param info The const ModInfo& to find a path for.
/// @return The path to the directory.
inline std::string get_data_dir(modloader::ModInfo const& info) {
    return get_data_dir(info.id);
}

/// @brief Returns a path to the persistent configuration file for ID.
/// @param id The id to find a path for.
/// @return The path to the config.
BS_HOOKS_EXPORT std::string get_config_path(std::string_view id) noexcept;

/// @brief Returns a path to the persistent configuration file for the provided const ModInfo&.
/// @param info The const ModInfo& to find a path for.
/// @return The path to the config.
inline std::string get_config_path(modloader::ModInfo const& info) {
    return get_config_path(info.id);
}

// Allows concatenation of macros such as __LINE__ to other statements
#define CONCAT_WRAPPED(x, y) x##y
#define CONCAT(x, y) CONCAT_WRAPPED(x, y)

// Thank god for this GCC ({}) extension which "evaluates to the last statement"
#define BS_HOOK_DO_UNLESS(err, logger, ...) ({                           \
    auto&& __temp__ = (__VA_ARGS__);                                     \
    if (!__temp__) {                                                     \
        MACRO_LOG(logger, error, "{}", #__VA_ARGS__ " returned false!"); \
        err;                                                             \
    }                                                                    \
    ::i2c::unwrap_optionals(std::move(__temp__)); })

#define THROW_UNLESS(logger, ...) \
    BS_HOOK_DO_UNLESS(throw ::i2c::trace_exception(#__VA_ARGS__ " returned false!"), logger, __VA_ARGS__)

#define RES_OR_THROW_UNLESS(type, logger, ...) \
    BS_HOOK_DO_UNLESS(return ::i2c::result_or_throw<type>(#__VA_ARGS__ " returned false!"), logger, __VA_ARGS__)

// Logs error and RETURNS argument 1 IFF argument 2 boolean evaluates as false; else EVALUATES to argument 2
#define RET_UNLESS(retval, logger, ...) \
    BS_HOOK_DO_UNLESS(return retval, logger, __VA_ARGS__)

#define RET_DEF_UNLESS(logger, ...) \
    BS_HOOK_DO_UNLESS(return {}, logger, __VA_ARGS__)

#define RET_V_UNLESS(logger, ...) \
    BS_HOOK_DO_UNLESS(return, logger, __VA_ARGS__)

#define CRASH_UNLESS(...) \
    BS_HOOK_DO_UNLESS(::i2c::safe_abort(), ::i2c::logger, __VA_ARGS__)

#define SAFE_ABORT(...) \
    ::i2c::safe_abort(__VA_ARGS__)
