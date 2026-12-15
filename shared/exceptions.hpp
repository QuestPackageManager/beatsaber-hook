#pragma once

#include "utils.hpp"

// Forward declare so this can be included before Il2Cpp includes
struct Il2CppException;

// Exception contract
// ==================
// libbeatsaber-hook.so owns the process-wide C++ exception runtime, so a thrown type is catchable across a .so
// boundary only if its typeinfo has exactly one definition in the whole process. That is true of the libc++abi
// types (std::exception, std::runtime_error, std::logic_error, std::invalid_argument, std::out_of_range,
// std::length_error, std::range_error, std::overflow_error, std::underflow_error, std::bad_alloc,
// std::bad_array_new_length, std::bad_cast, std::bad_typeid, std::bad_exception, std::type_info) and of
// i2c::trace_exception, whose key function is in libbeatsaber-hook.so. It is false of types defined in libc++
// (std::bad_optional_access, std::bad_variant_access, std::bad_expected_access, std::system_error,
// std::future_error, ...), in fmt, in utfcpp or in a mod: those libraries are statically linked into every DSO, so
// each DSO has its own copy of their typeinfo. Such a type is only catchable across the boundary as one of its
// libc++abi bases.
//
// The public API therefore has exactly two shapes:
//   * every function libbeatsaber-hook.so exports is `noexcept`. Failures come back in band: as an
//     `i2c::result<T>`, or as a logged sentinel (nullptr / false / empty). No exception crosses the library
//     boundary in either direction, so mods and beatsaber-hook agree on the exception runtime by construction.
//   * the header-only APIs that report failure by throwing (ArrayW/ListW bounds checks, safe_ptr accessors, the
//     StringW UTF-8 conversions, and the throwing mode of the `i2c::result<T>`-selectable family such as
//     `run_method`, `get_field` and `cast`) throw only i2c::trace_exception or a libc++abi type from the list
//     above. They are instantiated inside the mod, so the throw and its catch are that mod's own code.
//
// `noexcept` means an unexpected throw is a std::terminate rather than a propagate; in practice the only throws
// left inside a `noexcept` function are allocation failures and std::mutex/std::thread system errors.
namespace i2c {
    // Returns a legible string from an Il2CppException*
    BS_HOOKS_EXPORT std::string exception_to_string(Il2CppException const* ex) noexcept;

    BS_HOOKS_EXPORT size_t capture_backtrace(void** buffer, uint16_t max, uint16_t skip = 0) noexcept;

    struct BS_HOOKS_EXPORT trace_exception : std::runtime_error {
        constexpr static uint16_t STACK_TRACE_SIZE = 256;

        void* stacktrace_buffer[STACK_TRACE_SIZE];
        uint16_t stacktrace_size;

        trace_exception(std::string_view msg) : std::runtime_error(std::string(msg)) {
            // TODO: Eventually skip two frames (assuming no inlined methods) for this constructor and the captured backtrace call.
            stacktrace_size = capture_backtrace(stacktrace_buffer, STACK_TRACE_SIZE, 0);
        }
        // Out-of-line key function: emits the vtable/typeinfo only in libbeatsaber-hook, so mods
        // catch the same trace_exception RTTI across the DSO boundary instead of each emitting
        // their own weak copy.
        ~trace_exception() override;
        void log_backtrace() const noexcept;

        [[nodiscard]] virtual char const* what() const noexcept override {
            log_backtrace();
            return std::runtime_error::what();
        }
    };

    template <typename T>
    T result_or_throw(std::string msg) noexcept(i2c::is_result_v<T>) {
        if constexpr (is_result_v<T>) {
            return T(std::unexpect, std::move(msg));
        } else {
            throw trace_exception(msg);
        }
    }

    /// @brief Returns the value of `res`, or throws `i2c::trace_exception` carrying its error message.
    /// The counterpart of `result_or_throw` for an already-computed result: it implements a throwing API as a thin
    /// wrapper over a `noexcept` result-returning one, so the throw itself happens in the caller's code, never
    /// inside a function exported by libbeatsaber-hook.so.
    /// @tparam T The value type of the result.
    /// @param res The result to unwrap.
    /// @return The value held by `res`.
    template <typename T>
    T value_or_throw(i2c::result<T>&& res) {
        if (!res) {
            throw trace_exception(std::move(res).error());
        }
        return std::move(*res);
    }
}
