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

## Weak references

Use `weak_safe_ptr<T>` from [safeptr.hpp](shared/safeptr.hpp) when your code can
discard an entry after the game releases its managed object. For example, a native
table can remember which object a piece of metadata belongs to, even if the GC
later reuses the same address for another object.

```cpp
safe_ptr<Il2CppObject*> owner = object;
weak_safe_ptr<Il2CppObject*> weak = owner;  // Same as owner.downgrade().
owner.clear();

if (auto current = weak.lock()) {
    // current roots this instance until the last strong copy is released.
}
weak.clear();
```

- As with `safe_ptr`, use `emplace(object)` or assignment to replace a pointer or wrapper
  such as `StringW`. Use `clear()` to release the reference. Copies share one weak GC handle
  until the last copy releases it. `weak.swap(other)` exchanges two observers.
- `std::move(owner).downgrade()` registers the weak handle before releasing that strong copy.
- `expired()` reports an empty handle or a collected wrapper. `matches(object)` checks
  managed identity against a known live reference. Both are snapshots and allocate no strong root.
- Call `lock()` on an IL2CPP-attached thread. For Unity objects, use the main thread.
  If Unity destroys an object while its managed wrapper is still reachable,
  `expired()` is false and the wrapper can still match, but `lock()` returns an empty
  `safe_ptr` when Unity checks are enabled. Recheck any strong Unity reference after a yield.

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
