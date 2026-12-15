#include "exceptions.hpp"
#include "stringw.hpp"
#include "tests.hpp"

#include <stdexcept>
#include <string_view>

// test-beatsaber-hook is a separate DSO from libbeatsaber-hook, so these exercise the cross-DSO
// exception boundary. strappend is implemented in libbeatsaber-hook and throws trace_exception on
// malformed UTF-8 before touching il2cpp, which lets the test focus on the ABI boundary.
namespace {
    constexpr char const* bad_utf8 = "\xFF";
    constexpr std::string_view bad_utf8_view{bad_utf8, 1};

    void throw_from_library() {
        (void) i2c::strs::strappend(bad_utf8_view, static_cast<Il2CppString const*>(nullptr));
    }
}  // namespace

// The typed catch requires trace_exception's RTTI to be the canonical copy exported by
// libbeatsaber-hook (its out-of-line destructor is the key function), not a weak copy emitted into
// this test DSO.
TEST(cross_dso_trace_exception_typed_catch) {
    try {
        throw_from_library();
    } catch (i2c::trace_exception const& e) {
        LOG_OK("Caught trace_exception thrown by libbeatsaber-hook across the DSO boundary: {}", e.what());
        return;
    } catch (std::exception const& e) {
        LOG_FAIL("trace_exception was caught as std::exception instead of trace_exception: {}", e.what());
        return;
    }
    LOG_FAIL("libbeatsaber-hook did not throw trace_exception");
}

// Catching through std::runtime_error / std::exception also requires the shared exception runtime
// and canonical base RTTI (provided by libsl2.so) to be used by both DSOs.
TEST(cross_dso_trace_exception_base_catches) {
    bool caught_runtime_error = false;
    try {
        throw_from_library();
    } catch (std::runtime_error const& e) {
        caught_runtime_error = true;
        LOG_OK("Caught trace_exception as std::runtime_error across the DSO boundary: {}", e.what());
    } catch (std::exception const& e) {
        LOG_FAIL("trace_exception was caught as std::exception instead of std::runtime_error: {}", e.what());
    }
    if (!caught_runtime_error) {
        LOG_FAIL("libbeatsaber-hook did not throw a std::runtime_error-derived exception");
    }

    bool caught_exception = false;
    try {
        throw_from_library();
    } catch (std::exception const& e) {
        caught_exception = true;
        LOG_OK("Caught trace_exception as std::exception across the DSO boundary: {}", e.what());
    }
    if (!caught_exception) {
        LOG_FAIL("libbeatsaber-hook did not throw a std::exception-derived exception");
    }
}
