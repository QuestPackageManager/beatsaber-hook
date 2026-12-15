# Beat Saber Quest (il2cpp) C++ modding framework

_known by literally no one as pineappl_

## Information

This library offers a wide realm of C++20 features for modding il2cpp games on Android devices (specifically meant for the Oculus Quest 1/2/3).

Do not be put off by the name: `beatsaber-hook`, this is entirely game agnostic.

The only dependencies it requires are a way of determining the application ID, currently done by calling a modloader exposed function from: [scotland2](https://github.com/sc2ad/scotland2), a [logging library](https://github.com/Fernthedev/paperlog), and a [hooking api](https://github.com/sc2ad/Flamingo).

It also requires that the game is of a unity version >= 6000. Some other versions are theoretically supported with compile defines, but are currently not tested.

It is also required that il2cpp functionality is not stripped, ex: exports from the `libil2cpp.so` match most of the symbol names here (with an `il2cpp_` prefix): [shared/api.hpp](./shared/api.hpp#L30).

## High Level Functionality

This framework provides a good deal of functionality, including, but not limited to, the following:

- `i2c` API, for accessing the exported API in a more ergonomic and type safe manner
- Runtime type checking
- Detailed exceptions with backtraces
- Method hooking
- Helpers for parsing many ARM64 instructions (`capstone.hpp`)
- Interop with [the modloader](https://github.com/sc2ad/scotland2)
- Exposal of many non-exported il2cpp API functions
- Wrappers for commonly used types
- [Rapidjson](https://github.com/Tencent/rapidjson)

## Usage

`beatsaber-hook` is what I consider to be a _library_. Thus, it does not do anything on ELF load, instead only when functions are called from mods does it do anything. (This is technically not quite true, as it does initialize capstone, but nothing else.)

The most important thing to note is timing: **Most beatsaber-hook functions require `il2cpp_init` to be called!**

This means that if you have a modloader that performs things _before_ that call (as mine does), you will need to delay calling any of these functions (in `i2c`) until that point.

Typically, the workflow for a mod involves hooking into some existing game functionality on `load` (called after `il2cpp_init`) and initializing the bs-hook API, which will cache most of its accesses.

This is done simply by calling `i2c::functions::initialize()`, or by calling any `i2c` API function that uses `i2c::functions` internally.

## Error Handling

Rather than committing every API to one error-handling style, `beatsaber-hook` generally lets the caller pick between throwing and non-throwing forms.

For member access functions (`i2c::run_method`, `i2c::get_property`/`set_property`, `i2c::get_field`/`set_field`, `i2c::new_ctor`, `cast`, ...), the convention is selected via the template return type itself:

- Passing a plain type (e.g. `int`, `StringW`) throws (an `i2c::trace_exception`-derived exception) on failure.
- Passing `i2c::result<T>` — an alias for `std::expected<T, std::string>` — instead returns a `std::expected`, and the call becomes `noexcept`.

```cpp
// Throws on failure
auto value = i2c::run_method<int>({"System", "Int32"}, "Parse", StringW("notanint"));

// Returns std::expected<int, std::string> instead, and cannot throw
auto result = i2c::run_method<i2c::result<int>>({"System", "Int32"}, "Parse", StringW("notanint"));
if (!result.has_value()) {
    logger.error("Parse failed: {}", result.error());
}
```

`i2c::result<>` (`T` defaults to `void`) is used for calls with no return value, e.g. `i2c::set_property<i2c::result<>>(instance, "Length", 5)`.

Note that `std::optional<T>` is **not** interchangeable with `i2c::result<T>` here — this family only recognizes plain-`T` (throwing) or `i2c::result<T>` (expected) as the template argument.

### `noexcept` and the exported ABI

Every function `libbeatsaber-hook.so` exports is `noexcept`. A failure in an exported function comes back in band: as an `i2c::result<T>`, or as a logged sentinel value (`nullptr` / `false` / empty). No exception crosses the library boundary in either direction.

The throwing half of the API is therefore header-only: it is instantiated inside your mod, so its throw and its `catch` are your DSO's own code. What it throws is a type beatsaber-hook vendors — declared in `shared/` with an out-of-line key function, so its typeinfo and vtable are emitted once, by `libbeatsaber-hook.so` (`i2c::trace_exception`) — and never a libc++ or header-only-library type such as `std::bad_optional_access` or `utf8::exception`, whose typeinfo is duplicated per DSO. A std exception that beatsaber-hook can hit (an allocation, a parse, a lock) is turned into an `i2c::result` error or wrapped instead of forwarded. See [ABI and symbol visibility](#abi-and-symbol-visibility) for what this means across a `.so` boundary, and the contract at the top of `shared/exceptions.hpp`.

Two consequences when you add to the library, and the same rules if you export symbols from your own mod:

- A throwing path in an exported function must return an error instead. `i2c::value_or_throw` does the reverse (a `noexcept` `i2c::result<T>` core plus a thin throwing wrapper), e.g. `i2c::strs::try_strappend` is the exported `noexcept` form and `i2c::strs::strappend` the throwing wrapper.
- `noexcept` means an unexpected throw is a `std::terminate` instead of a propagate. The only throws left inside a `noexcept` function are allocation failures and `std::mutex`/`std::thread` system errors.

## ABI and symbol visibility

beatsaber-hook hides symbols from its statically linked libc++, libc++abi, `libunwind.a` and compiler runtime archives (`-Wl,--exclude-libs`), so `libbeatsaber-hook.so` provides no C++ runtime symbols at all. Mods are expected to use and localize their own libc++ the same way.

The library is built with hidden visibility. Every out-of-line declaration in `shared/` (functions, function-pointer tables, and globals) is annotated with `BS_HOOKS_EXPORT` so it remains exported; header-only templates and inline helpers are instantiated by each mod, so they do not need an out-of-line export annotation. Internal-only headers live in `src/`.

Capstone symbols are intentionally exported: the public `capstone.hpp` exposes Capstone types and inline helpers that call `cs_malloc`/`cs_disasm_iter`/`cs_free`, so `libbeatsaber-hook.so` acts as the shared Capstone provider and mods must use matching Capstone headers/ABI.

C++ exceptions stay inside the DSO that threw them. `libbeatsaber-hook.so` exports no libc++abi (`__cxa_*`, `__gxx_personality_v0`) and no `std::` exception typeinfo, so beatsaber-hook and every mod each run a private libc++abi copy. Sharing one runtime would make an exception catchable across a boundary — a `catch` matches on `typeinfo` object identity, and libc++abi keeps the in-flight exception and the handler chain in its own globals — but the library does not take that role. Instead:

- failure that a caller must see comes back as an `i2c::result<T>` or a logged sentinel value, not as an exception,
- the APIs that do throw are header-only, so their `throw` and their `catch` are compiled into the same mod, and
- the types beatsaber-hook throws are its own: declared in `shared/` with an out-of-line key function, so the typeinfo and vtable are emitted once, by `libbeatsaber-hook.so`. `i2c::trace_exception` is one. A type vendored like this is catchable by its own type from any DSO, while its `std::` base classes are not — `catch (std::exception&)` around another DSO's throw does not match — so catch vendored exceptions by their own type.

A std exception that a mod's own code can produce (a container's `std::bad_alloc`, a `std::system_error` from `std::thread`) stays between that mod and the STL. What beatsaber-hook never does is pass one across the library boundary: code that can hit one returns an `i2c::result` error or wraps it in a vendored type.

Mods should hide their own statically linked C++ archives the same way, so nothing binds to another DSO's copy:

```
-Wl,--exclude-libs,libc++_static.a -Wl,--exclude-libs,libc++abi.a \
-Wl,--exclude-libs,libunwind.a -Wl,--exclude-libs,libclang_rt.builtins-aarch64-android.a
```

## Building + Contributing

All contributions are welcome, [license available here](./LICENSE).

In order to build, the recommended way is to use [QPM](https://github.com/QuestPackageManager/QPM.CLI). Run `qpm restore` and `qpm qmod zip` to create `beatsaber-hook.qmod`, which can be installed by any quest mod installer.

This library now also statically links against [capstone](https://github.com/aquynh/capstone) in order to perform _better_ instruction parsing. This CAN be removed, but note that many features will be broken or otherwise damaged.

It also includes [rapidjson](https://github.com/Tencent/rapidjson).

There are a few defines that can control the built code:

- `UNITY_2019`/`UNITY_2021`/`UNITY_6`: Sets the target unity version. Exactly one should be defined; currently set in `CMakeLists.txt`.
- `UNITY_6_3`: Also define alongside `UNITY_6` for Unity 6000.3 metadata resolution; currently enabled in `CMakeLists.txt`. Omit it for earlier Unity 6 versions.
- `HAS_CODEGEN`: Assumes a codegen-like library is present that provides headers for all C# types.
- `BS_HOOK_MATCH_UNSAFE`: Disables checks for method size and existence in `MAKE_HOOK_MATCH`.
- `SUPPRESS_MACRO_LOGS`: Disables a number of primarily error log messages.
- `PERSISTENT_DIR`: Override the base directory for mod data storage.
- `CONFIG_PATH_FORMAT`: Override the directory for mod config files.
- `NO_EVENT_CALLBACK_INVOKE_SAFETY`: Disables safety for events being added to a `basic_event_callback` during an invoke.
- `EXCEPTION_MESSAGE_SIZE`: Maximum size for il2cpp exception message formatting.

## Running tests

Tests are automatically compiled but not run. To run the tests, create and install the qmod by running `qpm qmod zip --import .\mod.tests.json test-beatsaber-hook`, then inspect the log. Note that tests failing will not necessarily cause the game to crash, and in fact rarely should.

## Acknowledgements

This wouldn't have been possible without a few people who have helped immensely.

- [emulamer](https://github.com/emulamer/): Created [BeatOn](https://github.com/emulamer/BeatOn), provided support, tested, and in general just a great person to talk to. This wouldn't exist at all if not for him motivating me to keep working.
- [jakibaki](https://github.com/jakibaki/): Created the library that actually supports all of the mod loading, as well as a lot of support when developing (and bearing with my annoying questions).
- [leo60228](https://github.com/leo60228): Created the custom colors mod using jakibaki's mod loader. The first mod that used her library.
- Trueavid#8335 (Discord): Helped test various things.
