#include "capstone.hpp"

#include "tests.hpp"

#include <dlfcn.h>

#include <string>
#include <string_view>

namespace {
    struct loaded_library {
        void* handle = nullptr;
        std::string_view path{};
    };

    loaded_library current_library() {
        Dl_info info{};
        if (dladdr(reinterpret_cast<void*>(&cs::get_handle), &info) == 0 || !info.dli_fname) {
            LOG_FAIL("Could not find the library cs::get_handle is in");
            return {};
        }
        std::string_view const path = info.dli_fname;
        // RTLD_NOLOAD only returns a handle to the already loaded libbeatsaber-hook.
        void* handle = dlopen(info.dli_fname, RTLD_NOLOAD | RTLD_LAZY);
        if (!handle) {
            auto const basename = std::string(path.substr(path.find_last_of('/') + 1));
            handle = dlopen(basename.c_str(), RTLD_NOLOAD | RTLD_LAZY);
        }
        if (!handle) {
            LOG_FAIL("Could not get a handle to libbeatsaber-hook: {}", dlerror());
            return {};
        }
        return {handle, path};
    }

    void* find_own_symbol(loaded_library const& library, char const* name) {
        void* symbol = dlsym(library.handle, name);
        if (!symbol) {
            LOG_FAIL("libbeatsaber-hook does not export {}: {}", name, dlerror());
            return nullptr;
        }
        Dl_info info{};
        if (dladdr(symbol, &info) == 0 || !info.dli_fname || std::string_view(info.dli_fname) != library.path) {
            LOG_FAIL("Exported symbol {} does not belong to libbeatsaber-hook", name);
            return nullptr;
        }
        return symbol;
    }
}  // namespace

// test-beatsaber-hook is a separate DSO from libbeatsaber-hook, so resolving Capstone's C API from
// libbeatsaber-hook's exports (and calling it with cs::get_handle()) proves mods can use the public
// capstone.hpp helpers without bundling their own Capstone.
TEST(capstone_symbols_exported_across_dso) {
    loaded_library const library = current_library();
    if (!library.handle) {
        return;
    }

    auto const cs_malloc_fn = reinterpret_cast<decltype(&cs_malloc)>(find_own_symbol(library, "cs_malloc"));
    auto const cs_disasm_iter_fn = reinterpret_cast<decltype(&cs_disasm_iter)>(find_own_symbol(library, "cs_disasm_iter"));
    auto const cs_free_fn = reinterpret_cast<decltype(&cs_free)>(find_own_symbol(library, "cs_free"));
    auto const cs_open_fn = reinterpret_cast<decltype(&cs_open)>(find_own_symbol(library, "cs_open"));
    if (!cs_malloc_fn || !cs_disasm_iter_fn || !cs_free_fn || !cs_open_fn) {
        return;
    }

    csh handle = cs::get_handle();
    if (!handle) {
        LOG_FAIL("cs::get_handle() returned a null capstone handle");
        return;
    }

    cs_insn* insn = cs_malloc_fn(handle);
    if (!insn) {
        LOG_FAIL("cs_malloc() failed using the handle exported by libbeatsaber-hook");
        return;
    }

    // ARM64 `ret` (0xd65f03c0), decoded via the Capstone C API imported from libbeatsaber-hook.
    uint32_t code = 0xd65f03c0;
    uint8_t const* code_ptr = reinterpret_cast<uint8_t const*>(&code);
    size_t code_size = sizeof(code);
    uint64_t address = reinterpret_cast<uint64_t>(&code);
    bool decoded = cs_disasm_iter_fn(handle, &code_ptr, &code_size, &address, insn);
    bool is_ret = decoded && cs::insn_match<ARM64_INS_RET>(insn);
    unsigned int insn_id = insn->id;
    cs_free_fn(insn, 1);

    if (!decoded) {
        LOG_FAIL("cs_disasm_iter() failed using the handle exported by libbeatsaber-hook");
        return;
    }
    if (!is_ret) {
        LOG_FAIL("cs_disasm_iter() decoded an unexpected instruction (id: {})", insn_id);
        return;
    }
    LOG_OK("Decoded ARM64 RET through libbeatsaber-hook's exported Capstone symbols");
}
