#pragma once

#include <memory>

#include "api.hpp"
#include "types.hpp"

#ifdef HAS_CODEGEN
namespace System {
    class String;
}
#endif

namespace i2c::strs {
#ifdef HAS_CODEGEN
    using str_t = System::String*;
    using const_str_t = System::String const*;
#else
    using str_t = Il2CppString*;
    using const_str_t = Il2CppString const*;
#endif

    template <typename T>
    concept convertible_to_il2cpp = std::is_constructible_v<std::string_view, T> || std::is_constructible_v<std::u16string_view, T> ||
                                    std::is_same_v<Il2CppString*, T> || std::is_same_v<str_t, T>;

    /// @brief Upper bound on UTF-8 bytes `convstr` produces per input UTF-16 code unit (a BMP character takes 3 bytes;
    /// a surrogate pair takes 4 bytes for 2 units).
    /// A buffer of `isz * max_utf8_per_utf16` bytes is always large enough for `convstr(char16_t const*, ...)`.
    inline constexpr std::size_t max_utf8_per_utf16 = 3;

    /// @brief Converts UTF-8 to UTF-16 (via utfcpp) into a caller-provided buffer.
    /// @param inp The UTF-8 input. Need not be null terminated. May be null only if `isz` is 0.
    /// @param outp The output buffer.
    /// @param isz The input length, in bytes.
    /// @param osz The output buffer capacity, in UTF-16 code units. Must be at least `isz` (the worst case), even if
    /// the converted string would be shorter; otherwise this fails without converting.
    /// @return The number of UTF-16 code units written (no null terminator), or an error if `osz < isz` or `inp` is not
    /// valid UTF-8 (invalid or truncated sequence, overlong, encoded surrogate, out of range). On a UTF-8 error the
    /// buffer contents are unspecified.
    BS_HOOKS_EXPORT i2c::result<std::size_t> convstr(char const* inp, char16_t* outp, int isz, int osz) noexcept;

    /// @brief Same as the 4-argument overload with `osz == sz`, which is always large enough, so this fails only if
    /// `inp` is not valid UTF-8.
    /// @param outp Must have room for at least `sz` UTF-16 code units.
    BS_HOOKS_EXPORT i2c::result<std::size_t> convstr(char const* inp, char16_t* outp, int sz) noexcept;

    /// @brief Converts UTF-16 to UTF-8 (via utfcpp) into a caller-provided buffer.
    /// @param inp The UTF-16 input. Need not be null terminated. May be null only if `isz` is 0. Must not contain
    /// unpaired surrogates (see warning).
    /// @param outp The output buffer.
    /// @param isz The input length, in UTF-16 code units.
    /// @param osz The output buffer capacity, in bytes. Must be at least `isz * max_utf8_per_utf16` (the worst case),
    /// even if the converted string would be shorter; otherwise this fails without converting.
    /// @return The number of bytes written (no null terminator), or an error if `osz` is below the worst case.
    /// @warning Unpaired surrogates in `inp` are undefined behavior. C# strings may legally contain them (e.g. a string
    /// sliced through the middle of an emoji), so don't rely on the result for such strings. The current
    /// implementation returns an error for them, but that is not a guarantee.
    BS_HOOKS_EXPORT i2c::result<std::size_t> convstr(char16_t const* inp, char* outp, int isz, int osz) noexcept;

    /// @brief Converts an il2cpp string to UTF-8.
    /// @throws i2c::trace_exception If `convstr` fails (it currently does for unpaired surrogates).
    /// @warning Unpaired surrogates in `str` are undefined behavior (see the warning on `convstr`).
    /// A null `str` gives an empty string, like the other to_* converters.
    inline std::string to_string(Il2CppString const* str) {
        if (!str) {
            return {};
        }
        std::string val;
        i2c::result<std::size_t> len = 0;
        // std::string::resize_and_overwrite(count, op) (C++23) works in three steps:
        //   1. It makes `val` own a buffer of at least `count` chars WITHOUT zero-filling it (unlike std::string(n, '\0')
        //      or resize(n), which write `count` zeroes we'd immediately overwrite).
        //   2. It calls op(buf, count), where `buf` points to that buffer; we convert straight into it. `count` is the
        //      worst case (3 bytes per UTF-16 unit), so convstr always has room.
        //   3. op returns how many chars it actually wrote, and the string's size becomes exactly that (the rest of the
        //      buffer is discarded), so no separate resize is needed.
        // On a conversion error op returns 0, leaving `val` empty. op must not throw (throwing from it is undefined
        // behavior), so the error is stashed in `len` and thrown after resize_and_overwrite returns.
        auto convert = [&](char* buf, std::size_t size) noexcept {
            len = convstr(str->chars, buf, str->length, static_cast<int>(size));
            return len.value_or(0);
        };
        val.resize_and_overwrite(static_cast<std::size_t>(str->length) * max_utf8_per_utf16, convert);
        if (!len) {
            throw i2c::trace_exception(len.error());
        }
        return val;
    }
    inline std::u16string to_u16string(Il2CppString const* str) {
        if (!str) {
            return {};
        }
        return {str->chars, static_cast<std::size_t>(str->length)};
    }
    inline std::wstring to_wstring(Il2CppString const* str) {
        if (!str) {
            return {};
        }
        return {str->chars, str->chars + str->length};
    }
    inline std::u16string_view to_u16string_view(Il2CppString* inst) noexcept {
        if (!inst) {
            return {};
        }
        return {inst->chars, inst->chars + inst->length};
    }
    inline std::u16string_view to_u16string_view(Il2CppString const* inst) noexcept {
        if (!inst) {
            return {};
        }
        return {inst->chars, inst->chars + inst->length};
    }

    BS_HOOKS_EXPORT Il2CppString* alloc_str(std::string_view str) noexcept;
    BS_HOOKS_EXPORT Il2CppString* alloc_str(std::u16string_view str) noexcept;

    /// @brief Non-throwing form of the UTF-8 `strappend` overloads: allocates a new il2cpp string holding `lhs`
    /// followed by `rhs`, reporting malformed UTF-8 as an error instead of throwing.
    /// @return The new string, or `convstr`'s error message if the UTF-8 operand is not valid UTF-8.
    BS_HOOKS_EXPORT i2c::result<Il2CppString*> try_strappend(std::string_view const lhs, Il2CppString const* rhs) noexcept;
    /// @copydoc try_strappend(std::string_view const, Il2CppString const*)
    BS_HOOKS_EXPORT i2c::result<Il2CppString*> try_strappend(Il2CppString const* lhs, std::string_view const rhs) noexcept;

    /// @brief Allocates a new il2cpp string holding `lhs` followed by `rhs`.
    /// The UTF-8 overloads convert with `convstr` and throw `i2c::trace_exception` if the input is not valid UTF-8
    /// (even when the other operand is null); use `try_strappend` to receive the error as an `i2c::result` instead.
    /// The UTF-16 and il2cpp string overloads cannot fail.
    /// A string_view / u16string_view whose `data()` is null counts as a null string, like a null `Il2CppString*`.
    /// If one side is null, returns a copy of the other; if both are null, returns null.
    inline Il2CppString* strappend(std::string_view const lhs, Il2CppString const* rhs) {
        return i2c::value_or_throw(try_strappend(lhs, rhs));
    }
    BS_HOOKS_EXPORT Il2CppString* strappend(std::u16string_view const lhs, Il2CppString const* rhs) noexcept;
    inline Il2CppString* strappend(Il2CppString const* lhs, std::string_view const rhs) {
        return i2c::value_or_throw(try_strappend(lhs, rhs));
    }
    BS_HOOKS_EXPORT Il2CppString* strappend(Il2CppString const* lhs, std::u16string_view const rhs) noexcept;
    BS_HOOKS_EXPORT Il2CppString* strappend(Il2CppString const* lhs, Il2CppString const* rhs) noexcept;

    // The std::string_view comparison overloads below compare element by element, i.e. UTF-8 bytes against UTF-16 code
    // units, so they only match for ASCII. They are deprecated: convert to UTF-16 first (e.g. with convstr), or compare
    // through StringW, which does.
    // TODO: Remove the deprecated std::string_view overloads of strcomp/strless/strstart/strend in the next major version (10.0.0).
    [[deprecated("Compares UTF-8 bytes against UTF-16 code units, so only ASCII matches. Convert rhs to UTF-16 first (StringW's comparison operators do this).")]]
    BS_HOOKS_EXPORT bool strcomp(Il2CppString const* lhs, std::string_view const rhs) noexcept;
    BS_HOOKS_EXPORT bool strcomp(Il2CppString const* lhs, std::u16string_view const rhs) noexcept;
    BS_HOOKS_EXPORT bool strcomp(Il2CppString const* lhs, Il2CppString const* rhs) noexcept;

    [[deprecated("Compares UTF-8 bytes against UTF-16 code units, so only ASCII matches. Convert rhs to UTF-16 first (StringW's comparison operators do this).")]]
    BS_HOOKS_EXPORT bool strless(Il2CppString const* lhs, std::string_view const rhs) noexcept;
    BS_HOOKS_EXPORT bool strless(Il2CppString const* lhs, std::u16string_view const rhs) noexcept;
    BS_HOOKS_EXPORT bool strless(Il2CppString const* lhs, Il2CppString const* rhs) noexcept;

    [[deprecated("Compares UTF-8 bytes against UTF-16 code units, so only ASCII matches. Convert rhs to UTF-16 first (StringW's comparison operators do this).")]]
    BS_HOOKS_EXPORT bool strstart(Il2CppString const* lhs, std::string_view const rhs) noexcept;
    BS_HOOKS_EXPORT bool strstart(Il2CppString const* lhs, std::u16string_view const rhs) noexcept;
    BS_HOOKS_EXPORT bool strstart(Il2CppString const* lhs, Il2CppString const* rhs) noexcept;

    [[deprecated("Compares UTF-8 bytes against UTF-16 code units, so only ASCII matches. Convert rhs to UTF-16 first (StringW's comparison operators do this).")]]
    BS_HOOKS_EXPORT bool strend(Il2CppString const* lhs, std::string_view const rhs) noexcept;
    BS_HOOKS_EXPORT bool strend(Il2CppString const* lhs, std::u16string_view const rhs) noexcept;
    BS_HOOKS_EXPORT bool strend(Il2CppString const* lhs, Il2CppString const* rhs) noexcept;

    namespace detail {
        /// Calls `f(buf)` with an uninitialized UTF-16 buffer of `units` code units: on the stack when short, otherwise
        /// on the heap. The buffer is only valid during the call.
        template <typename F>
        decltype(auto) with_u16_buffer(std::size_t const units, F&& f) {
            constexpr std::size_t stack_units = 256;
            if (units <= stack_units) {
                char16_t buf[stack_units];
                return f(static_cast<char16_t*>(buf));
            }
            return f(std::make_unique_for_overwrite<char16_t[]>(units).get());
        }

        /// Converts UTF-8 `str` to UTF-16 in a temporary buffer and returns `f(converted)`, where `converted` is an
        /// `i2c::result<std::u16string_view>`: a view of the result (a null view for a null `str`), or convstr's error
        /// if `str` is not valid UTF-8. The view is only valid during the call.
        template <typename F>
        decltype(auto) with_utf16(std::string_view const str, F&& f) {
            using converted = i2c::result<std::u16string_view>;
            if (!str.data()) {
                return f(converted(std::u16string_view()));
            }
            auto convert = [&](char16_t* buf) -> decltype(auto) {
                auto len = convstr(str.data(), buf, static_cast<int>(str.size()));  // str.size() units always fit
                if (!len) {
                    return f(converted(std::unexpected(std::move(len.error()))));
                }
                return f(converted(std::u16string_view(buf, *len)));
            };
            return with_u16_buffer(str.size(), convert);
        }
    }  // namespace detail

#ifdef HAS_CODEGEN
    inline Il2CppString* strappend(std::string_view const lhs, System::String const* rhs) {
        return strappend(lhs, reinterpret_cast<Il2CppString const*>(rhs));
    }
    inline Il2CppString* strappend(std::u16string_view const lhs, System::String const* rhs) noexcept {
        return strappend(lhs, reinterpret_cast<Il2CppString const*>(rhs));
    }
    inline Il2CppString* strappend(Il2CppString const* lhs, System::String const* rhs) noexcept {
        return strappend(lhs, reinterpret_cast<Il2CppString const*>(rhs));
    }

    inline bool strcomp(Il2CppString const* lhs, System::String const* rhs) noexcept {
        return strcomp(lhs, reinterpret_cast<Il2CppString const*>(rhs));
    }

    inline bool strless(Il2CppString const* lhs, System::String const* rhs) noexcept {
        return strless(lhs, reinterpret_cast<Il2CppString const*>(rhs));
    }

    inline bool strstart(Il2CppString const* lhs, System::String const* rhs) noexcept {
        return strstart(lhs, reinterpret_cast<Il2CppString const*>(rhs));
    }

    inline bool strend(Il2CppString const* lhs, System::String const* rhs) noexcept {
        return strend(lhs, reinterpret_cast<Il2CppString const*>(rhs));
    }
#endif
}

// C# strings can only have 'int' max length.
template <int sz>
struct ConstString {
    using ptr = i2c::strs::str_t;
    using const_ptr = i2c::strs::const_str_t;

    // Manually allocated string, dtor destructs in place
    // A UTF-8 literal of N bytes may produce fewer than N UTF-16 code units, so length is the converted size.
    // (Done in the body: `chars` is initialized after `length`, so converting in the init list would be overwritten.)
    // Throws i2c::trace_exception if the literal is not valid UTF-8.
    ConstString(char const (&st)[sz]) {
        auto const len = i2c::strs::convstr(st, chars, sz - 1);
        if (!len) {
            throw i2c::trace_exception(len.error());
        }
        length = static_cast<int>(*len);
    }
    constexpr ConstString(char16_t const (&st)[sz]) noexcept {
        for (int i = 0; i < length; i++) {
            chars[i] = st[i];
        }
    }
    // Copies allowed? But should probably be avoided.
    ConstString(ConstString const&) noexcept = default;
    // Moves allowed
    ConstString(ConstString&&) noexcept = default;

    void init() noexcept { klass = i2c::functions::defaults->string_class; }

    constexpr operator ptr() noexcept {
        if (!klass) {
            klass = i2c::functions::defaults->string_class;
        }
        return unsafe_cast();
    }

    constexpr operator const_ptr() const noexcept {
        if (!klass) {
            const_cast<ConstString<sz>*>(this)->klass = i2c::functions::defaults->string_class;
        }
        return unsafe_cast();
    }

    constexpr ptr operator->() { return operator ptr(); }

    operator std::string() const { return i2c::strs::to_string(unsafe_cast()); }
    operator std::u16string() const { return i2c::strs::to_u16string(unsafe_cast()); }
    operator std::wstring() const { return i2c::strs::to_wstring(unsafe_cast()); }
    constexpr operator std::u16string_view const() const { return {chars, static_cast<std::size_t>(length)}; }
    constexpr operator std::u16string_view() { return {chars, static_cast<std::size_t>(length)}; }

   private:
    void* klass = nullptr;
    void* monitor = nullptr;
    int length = sz - 1;
    char16_t chars[sz] = {};

    ptr unsafe_cast() { return reinterpret_cast<ptr>(&klass); }
    const_ptr unsafe_cast() const { return reinterpret_cast<const_ptr>(&klass); }
};

struct StringW {
    using ptr = i2c::strs::str_t;
    using const_ptr = i2c::strs::const_str_t;

    using value = Il2CppChar;
    using const_value = Il2CppChar const;
    using pointer = Il2CppChar*;
    using const_pointer = Il2CppChar const*;
    using reference = Il2CppChar&;
    using const_reference = Il2CppChar const&;

    using iterator = pointer;
    using const_iterator = const_pointer;

    constexpr StringW() noexcept : inst(nullptr) {}
    constexpr StringW(std::nullptr_t npt) noexcept : inst(npt) {}
    constexpr StringW(void* ins) noexcept : inst(static_cast<Il2CppString*>(ins)) {}
    constexpr StringW(Il2CppString* ins) noexcept : inst(ins) {}
    template <int sz>
    constexpr StringW(ConstString<sz>& str) noexcept : StringW(static_cast<ptr>(str)) {}
    // Dynamically allocated string
    template <i2c::strs::convertible_to_il2cpp T>
    StringW(T const& str) : inst(i2c::strs::alloc_str(str)) {}

#ifdef HAS_CODEGEN
    constexpr StringW(System::String* ins) noexcept : inst(static_cast<Il2CppString*>(static_cast<void*>(ins))) {}
#endif

    constexpr StringW(StringW const&) noexcept = default;
    constexpr StringW(StringW&&) noexcept = default;

    constexpr StringW& operator=(StringW const&) noexcept = default;

    constexpr void* convert() const noexcept { return const_cast<void*>(static_cast<void*>(inst)); }
    constexpr bool operator==(std::nullptr_t) const noexcept { return !inst; }

    constexpr operator ptr() const noexcept { return static_cast<ptr>(static_cast<void*>(inst)); }
    constexpr operator const_ptr() const noexcept { return static_cast<const_ptr>(static_cast<void*>(inst)); }

    constexpr ptr operator->() noexcept { return static_cast<ptr>(static_cast<void*>(inst)); }
    constexpr const_ptr operator->() const noexcept { return static_cast<const_ptr>(static_cast<void*>(inst)); }

    constexpr operator bool() noexcept { return inst != nullptr; }
    constexpr operator bool() const noexcept { return inst != nullptr; }

    [[nodiscard]] inline il2cpp_array_size_t size() const noexcept { return inst->length; }
    inline bool empty() const noexcept { return size() == 0; }

    template <i2c::strs::convertible_to_il2cpp T>
    bool operator==(T const& rhs) const noexcept {
        auto compare = [&](auto const& r) { return i2c::strs::strcomp(inst, r); };
        return compare_as_utf16(rhs, compare);
    }
    bool operator==(StringW const& rhs) const noexcept { return this->operator==(rhs.inst); }

    template <i2c::strs::convertible_to_il2cpp T>
    StringW& operator+=(T const& rhs) noexcept(noexcept(i2c::strs::strappend(inst, rhs))) {
        inst = i2c::strs::strappend(inst, rhs);
        return *this;
    }
    StringW& operator+=(StringW const& rhs) noexcept { return this->operator+=(rhs.inst); }

    template <i2c::strs::convertible_to_il2cpp T>
    StringW operator+(T const& rhs) const noexcept(noexcept(i2c::strs::strappend(inst, rhs))) {
        return i2c::strs::strappend(inst, rhs);
    }
    StringW operator+(StringW const& rhs) const noexcept { return this->operator+(rhs.inst); }

    template <i2c::strs::convertible_to_il2cpp T>
    bool operator<(T const& rhs) const noexcept {
        auto compare = [&](auto const& r) { return i2c::strs::strless(inst, r); };
        return compare_as_utf16(rhs, compare);
    }
    bool operator<(StringW const& rhs) const noexcept { return this->operator<(rhs.inst); }

    template <i2c::strs::convertible_to_il2cpp T>
    bool starts_with(T const& rhs) const noexcept {
        auto compare = [&](auto const& r) { return i2c::strs::strstart(inst, r); };
        return compare_as_utf16(rhs, compare);
    }
    bool starts_with(StringW const& rhs) const noexcept { return starts_with(rhs.inst); }

    template <i2c::strs::convertible_to_il2cpp T>
    bool ends_with(T const& rhs) const noexcept {
        auto compare = [&](auto const& r) { return i2c::strs::strend(inst, r); };
        return compare_as_utf16(rhs, compare);
    }
    bool ends_with(StringW const& rhs) const noexcept { return ends_with(rhs.inst); }

    iterator begin() { return inst->chars; }
    const_iterator begin() const { return inst->chars; }
    iterator end() { return inst->chars + inst->length; }
    const_iterator end() const { return inst->chars + inst->length; }

    operator std::span<value>() { return {begin(), end()}; }
    operator std::span<const_value>() const { return {begin(), end()}; }

    reference operator[](size_t const& idx) { return inst->chars[idx]; }
    const_reference operator[](size_t const& idx) const { return inst->chars[idx]; }

    operator std::string() const { return i2c::strs::to_string(inst); }
    operator std::u16string() const { return i2c::strs::to_u16string(inst); }
    operator std::wstring() const { return i2c::strs::to_wstring(inst); }
    operator std::u16string_view const() const { return i2c::strs::to_u16string_view(inst); }
    operator std::u16string_view() { return i2c::strs::to_u16string_view(inst); }

   private:
    /// Calls `f(rhs)`, first converting UTF-8 (anything viewable as std::string_view) to UTF-16 so the comparison is
    /// code unit against code unit. Invalid UTF-8 compares as false.
    /// Whether `T` is a UTF-8 operand (viewable as std::string_view, not as std::u16string_view).
    template <typename T>
    static constexpr bool is_utf8 = std::is_constructible_v<std::string_view, T const&> && !std::is_constructible_v<std::u16string_view, T const&>;

    template <typename T, typename F>
    static bool compare_as_utf16(T const& rhs, F&& f) noexcept {
        // TODO: Remove the deprecated std::string_view overloads of strcomp/strless/strstart/strend . Then this can be removed
        if constexpr (is_utf8<T>) {
            auto compare_converted = [&](i2c::result<std::u16string_view> const& rhs16) { return rhs16 && f(*rhs16); };
            return i2c::strs::detail::with_utf16(std::string_view(rhs), compare_converted);
        } else {
            return f(rhs);
        }
    }

    Il2CppString* inst;
};

template <i2c::strs::convertible_to_il2cpp T>
StringW operator+(T const lhs, StringW const& rhs) noexcept(noexcept(i2c::strs::strappend(lhs, static_cast<Il2CppString const*>(rhs.convert())))) {
    return i2c::strs::strappend(lhs, static_cast<Il2CppString const*>(rhs.convert()));
}
#ifdef HAS_CODEGEN
inline StringW operator+(System::String const* lhs, StringW const& rhs) noexcept {
    return i2c::strs::strappend(static_cast<Il2CppString const*>(static_cast<void const*>(lhs)), static_cast<Il2CppString const*>(rhs.convert()));
}
#endif

DEFINE_IL2CPP_DEFAULT_CLASS_REF(StringW, string);

static_assert(sizeof(StringW) == sizeof(void*));
static_assert(i2c::type_check::wrapper_ref_type<StringW>);

// StringW just wraps a string pointer, so it's ABI-equivalent to it (e.g. this permits constructing
// ArrayW<StringW>/ListW<StringW> from a std::vector<Il2CppString*>, see i2c::abi_convertible).
template <>
struct i2c::abi_convertible<StringW::ptr, StringW> : std::true_type {};

inline std::string format_as(StringW str) {
    if (!str) {
        return "StringW(null)";
    }
    return str;
}
