#pragma once

#include "utils.hpp"

// Forward declare so this can be included before Il2Cpp includes
struct Il2CppException;

// Exception contract
// ==================
// libbeatsaber-hook.so exports no C++ runtime symbols: libc++, libc++abi and the unwinder are hidden with
// -Wl,--exclude-libs, so every DSO in the process runs a private libc++abi. An exception is consequently not
// catchable across a .so boundary - a catch matches on typeinfo object identity, and libc++abi keeps the
// in-flight exception, the handler chain and the caught-exception stack in its own globals - and neither
// beatsaber-hook nor the modloader plays the part of a process-wide exception runtime.
//
// The public API keeps exceptions inside the DSO that throws them, with whichever error shape fits the call:
//   * every function libbeatsaber-hook.so exports is `noexcept`. Failure comes back in band: as an
//     `i2c::result<T>`, or as a logged sentinel (nullptr / false / empty). Nothing crosses the library
//     boundary as an exception, in either direction.
//   * the header-only APIs that report failure by throwing (ArrayW/ListW bounds checks, safe_ptr accessors,
//     the StringW UTF-8 conversions, and the throwing mode of the `i2c::result<T>`-selectable family such as
//     `run_method`, `get_field` and `cast`) are instantiated inside the mod, so the throw and its catch are
//     that mod's own code. They throw only types beatsaber-hook vendors, described below.
//   * an error path that can hit a std exception (std::bad_alloc from an allocation, std::out_of_range from
//     parsing, std::system_error from a lock or thread) returns an `i2c::result` error or wraps it in a
//     vendored type rather than forwarding it.
//
// A vendored exception type is declared in shared/ with an out-of-line key function, so its typeinfo and
// vtable get exactly one definition, in libbeatsaber-hook.so. i2c::trace_exception is one. That makes a
// vendored type the only kind of exception a mod can catch by type across a boundary; its std:: base classes
// have per-DSO typeinfo, so the catch must name `i2c::trace_exception&`, not `std::exception&`.
//
// The key function and the export are what make that single definition, so removing either silently takes
// `i2c::trace_exception&` off the table as a cross-DSO catch. Dropping both instead (plain type, weak typeinfo
// in every DSO) would restore `catch (std::exception&)` for a mod's own throws - measured, it is the only
// variant in which a std:: base catch matches - at the price of an RTTI copy per mod and no cross-DSO catch at
// all. Single definition is the chosen shape; `noexcept` on every export is what keeps the difference
// unreachable.
//
// One std type is still thrown on purpose: i2c::gc_allocator<T>::allocate throws std::bad_alloc and
// std::bad_array_new_length, because the named requirements for an allocator say it must and a container treats
// anything else as a contract violation. It is a thin wrapper over the `noexcept` i2c::gc_allocator<T>
// ::try_allocate, which returns the same failure as an i2c::result, and both the throw and the container's
// catch are in the DSO that instantiated the allocator.
//
// `noexcept` means an unexpected throw is a std::terminate rather than a propagate; in practice the only
// throws left inside a `noexcept` function are allocation failures and std::mutex/std::thread system errors.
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
