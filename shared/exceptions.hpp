#pragma once

#include "utils.hpp"

// Forward declare so this can be included before Il2Cpp includes
struct Il2CppException;

// Exception contract
// ==================
// libbeatsaber-hook.so exports no C++ runtime symbols: libc++, libc++abi and the unwinder are hidden with
// -Wl,--exclude-libs, so every DSO runs a private libc++abi. Neither beatsaber-hook nor the modloader is a
// process-wide exception runtime, so an exception is not catchable across a .so boundary: a catch matches on
// typeinfo object identity, and libc++abi keeps the in-flight exception in its own globals.
//
// The API keeps exceptions inside the DSO that throws them, in whichever error shape fits the call:
//   * every exported function is `noexcept` and reports failure in band, as an `i2c::result<T>` or a logged
//     sentinel (nullptr / false / empty);
//   * the throwing APIs are header-only (ArrayW/ListW bounds checks, safe_ptr accessors, the StringW UTF-8
//     conversions, the throwing mode of the `i2c::result<T>`-selectable family such as `run_method`, `get_field`
//     and `cast`), so their throw and its catch are the mod's own code;
//   * an error path that can hit a std exception - an allocation, a parse, a lock, a thread - returns a result
//     error or wraps it, rather than forwarding it.
//
// A throwing API therefore throws only a *vendored* type: declared in shared/ with an out-of-line key function,
// so its typeinfo and vtable have one definition, in libbeatsaber-hook.so. `i2c::trace_exception` is one. It is
// the only kind of exception a mod can catch by type across a boundary, and its std:: bases are not catchable
// there, so a mod catches `i2c::trace_exception&`, never `std::exception&`. Deleting the key function or the
// export quietly takes that catch away; `noexcept` on every export is what keeps the difference unreachable.
//
// `i2c::gc_allocator<T>::allocate` is the one std type still thrown, because the allocator requirements demand
// it; see shared/gc-alloc.hpp.
//
// `noexcept` means an unexpected throw is a std::terminate rather than a propagate. In practice the only throws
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
        // Out-of-line key function: this is what puts trace_exception's typeinfo and vtable in
        // libbeatsaber-hook.so alone. See the contract above.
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
    /// The counterpart of `result_or_throw` for an already-computed result: a throwing API as a thin wrapper over
    /// a `noexcept` result-returning one, so the throw happens in the caller's own code.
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
