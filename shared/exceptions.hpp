#pragma once

#include "utils.hpp"

// Forward declare so this can be included before Il2Cpp includes
struct Il2CppException;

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

    template <typename T>
    T value_or_throw(i2c::result<T>&& res) {
        if (!res) {
            throw trace_exception(std::move(res).error());
        }
        return std::move(*res);
    }

    template <typename T>
    T&& value_or_throw(T&& value) noexcept {
        return std::forward<T>(value);
    }
}
