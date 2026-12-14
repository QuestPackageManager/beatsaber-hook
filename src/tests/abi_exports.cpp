#include "api.hpp"

#include "tests.hpp"

#include <dlfcn.h>

#include <iterator>
#include <string>
#include <string_view>
#include <utility>

// Mods link libbeatsaber-hook ahead of their own statically linked libc++, so they bind their
// libc++ references to its exports and must not see its statically linked dependencies. Both halves
// of that promise are checked at build time by cmake/abi-check.cmake; these tests verify it in the
// process the mods actually run in.

namespace {

// The already loaded libbeatsaber-hook this test runs in, found through one of its own functions
struct loaded_library {
    void* handle = nullptr;
    std::string_view path{};
};

loaded_library current_library() {
    Dl_info info{};
    if (dladdr(reinterpret_cast<void*>(&i2c::functions::initialize), &info) == 0 || !info.dli_fname) {
        LOG_FAIL("Could not find the library i2c::functions::initialize is in");
        return {};
    }
    std::string_view const path = info.dli_fname;
    // RTLD_NOLOAD keeps this to the library that is already loaded, it never loads anything itself
    auto* handle = dlopen(info.dli_fname, RTLD_NOLOAD | RTLD_LAZY);
    if (!handle) {
        // The library can also be known under its soname alone, which is what mods link against
        handle = dlopen(path.substr(path.find_last_of('/') + 1).data(), RTLD_NOLOAD | RTLD_LAZY);
    }
    if (!handle) {
        LOG_FAIL("Could not get a handle to {}: {}", path, dlerror());
        return {};
    }
    return {handle, path};
}

// Whether a resolved symbol belongs to the library itself, since dlsym also searches its dependencies
bool is_own_symbol(void* symbol, loaded_library const& library) {
    Dl_info info{};
    return dladdr(symbol, &info) != 0 && info.dli_fname && std::string_view(info.dli_fname) == library.path;
}

// A symbol of the library, if it exports one
void* find_symbol(void* handle, std::string_view name) {
    auto const lookup = std::string(name);
    return dlsym(handle, lookup.c_str());
}

// The libc++ symbols mods resolve through libbeatsaber-hook, the same family cmake/abi-exports.txt pins
constexpr std::pair<std::string_view, std::string_view> required_symbols[] = {
    {"std::mutex::~mutex()", "_ZNSt6__ndk15mutexD1Ev"},
    {"std::mutex::lock()", "_ZNSt6__ndk15mutex4lockEv"},
    {"std::mutex::unlock()", "_ZNSt6__ndk15mutex6unlockEv"},
    {"std::condition_variable::~condition_variable()", "_ZNSt6__ndk118condition_variableD1Ev"},
    {"std::thread::~thread()", "_ZNSt6__ndk16threadD1Ev"},
    {"std::thread::join()", "_ZNSt6__ndk16thread4joinEv"},
    {"std::future_category()", "_ZNSt6__ndk115future_categoryEv"},
    {"std::bad_function_call::~bad_function_call()", "_ZNSt6__ndk117bad_function_callD1Ev"},
    {"std::__thread_struct::__thread_struct()", "_ZNSt6__ndk115__thread_structC2Ev"},
};

// Symbols of capstone, statically linked into libbeatsaber-hook, that must stay out of its exports
constexpr std::string_view hidden_symbols[] = {
    "cs_open",
    "cs_disasm",
    "MCInst_clear",
    "AArch64_printInst",
    "count_positive",
    "id2name",
};

}  // namespace

// Ensure mods can still resolve the libc++ symbols they bind to against libbeatsaber-hook's exports
TEST(libcxx_symbols_are_exported) {
    auto const library = current_library();
    if (!library.handle) return;

    auto failures = 0;
    for (auto const& [name, mangled] : required_symbols) {
        auto* symbol = find_symbol(library.handle, mangled);
        if (!symbol) {
            LOG_FAIL("{} ({}) is not exported by {}", name, mangled, library.path);
            ++failures;
        } else if (!is_own_symbol(symbol, library)) {
            LOG_FAIL("{} ({}) is no longer provided by {}", name, mangled, library.path);
            ++failures;
        }
    }

    if (failures == 0) {
        LOG_OK("All {} checked libc++ symbols are exported by {}", std::size(required_symbols), library.path);
    } else {
        LOG_FAIL("{} libc++ symbols are missing from {}", failures, library.path);
    }
}

// Ensure the statically linked capstone stays internal, so it cannot interpose with other mods' copies
TEST(static_dependency_symbols_are_hidden) {
    auto const library = current_library();
    if (!library.handle) return;

    auto failures = 0;
    for (auto const name : hidden_symbols) {
        auto* symbol = find_symbol(library.handle, name);
        if (symbol && is_own_symbol(symbol, library)) {
            LOG_FAIL("{} leaks out of {}, it would interpose with other mods' capstone", name, library.path);
            ++failures;
        }
    }

    if (failures == 0) {
        LOG_OK("No capstone symbols are exported by {}", library.path);
    }
}
