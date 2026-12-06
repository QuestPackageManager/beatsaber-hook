#pragma once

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

    /// @brief Converts UTF-8 to UTF-16 (via utfcpp's checked `utf8::utf8to16`) into a caller-provided buffer.
    /// @param inp The UTF-8 input. Need not be null terminated. May be null only if `isz` is 0.
    /// @param outp The output buffer. Nothing is written past `outp + osz`.
    /// @param isz The input length, in bytes.
    /// @param osz The output buffer capacity, in UTF-16 code units.
    /// @return The number of UTF-16 code units written. No null terminator is written.
    /// @throws i2c::trace_exception If the converted string does not fit in `osz` code units. `osz >= isz` always
    /// fits; use `utf16_length` to get the exact size.
    /// @throws utf8::exception If `inp` is not valid UTF-8 (`utf8::invalid_utf8`, `utf8::not_enough_room` for a
    /// truncated sequence, or `utf8::invalid_code_point`). Malformed input is never repaired or replaced.
    /// @note On either exception nothing is written past `outp + osz`, but the buffer contents are unspecified.
    std::size_t convstr(char const* inp, char16_t* outp, int isz, int osz);

    /// @brief Same as the 4-argument overload with `osz == sz`, which is always large enough, so this only throws
    /// for malformed UTF-8.
    /// @param outp Must have room for at least `sz` UTF-16 code units.
    std::size_t convstr(char const* inp, char16_t* outp, int sz);

    /// @brief Converts UTF-16 to UTF-8 (via utfcpp's checked `utf8::utf16to8`) into a caller-provided buffer.
    /// @param inp The UTF-16 input. Need not be null terminated. May be null only if `isz` is 0.
    /// @param outp The output buffer. Nothing is written past `outp + osz`.
    /// @param isz The input length, in UTF-16 code units.
    /// @param osz The output buffer capacity, in bytes.
    /// @return The number of bytes written. No null terminator is written.
    /// @throws i2c::trace_exception If the converted string does not fit in `osz` bytes.
    /// `osz >= isz * max_utf8_per_utf16` always fits; use `utf8_length` to get the exact size.
    /// @throws utf8::invalid_utf16 If `inp` contains an unpaired surrogate.
    /// @warning Lone surrogate support is questionable: C# strings may legally contain unpaired surrogates (e.g. a
    /// string sliced through the middle of an emoji), and such strings cannot be converted at all; they throw rather
    /// than being replaced with U+FFFD. Catch `utf8::invalid_utf16` if your strings may contain them.
    /// @note On either exception nothing is written past `outp + osz`, but the buffer contents are unspecified.
    std::size_t convstr(char16_t const* inp, char* outp, int isz, int osz);

    /// @brief The exact number of UTF-16 code units `convstr` produces for this UTF-8 input.
    /// @throws utf8::exception If `str` is not valid UTF-8.
    std::size_t utf16_length(std::string_view str);
    /// @brief The exact number of UTF-8 bytes `convstr` produces for this UTF-16 input.
    /// @throws utf8::invalid_utf16 If `str` contains an unpaired surrogate.
    std::size_t utf8_length(std::u16string_view str);

    /// @brief Converts an il2cpp string to UTF-8.
    /// @throws utf8::invalid_utf16 If the string contains an unpaired surrogate (see the warning on `convstr`).
    inline std::string to_string(Il2CppString* str) {
        // overallocate to the worst case, then resize to the actual size after conversion
        // TODO: Do we want to overallocate to the exact size? It would require a first pass to count the UTF-16 units, then a second pass to convert.
        std::string val(static_cast<std::size_t>(str->length) * max_utf8_per_utf16, '\0');
        val.resize(convstr(str->chars, val.data(), str->length, static_cast<int>(val.size())));
        return val;
    }
    inline std::u16string to_u16string(Il2CppString* str) {
        return {str->chars, static_cast<std::size_t>(str->length)};
    }
    inline std::wstring to_wstring(Il2CppString* str) {
        return {str->chars, str->chars + str->length};
    }
    inline std::u16string_view to_u16string_view(Il2CppString* inst) {
        return {inst->chars, inst->chars + inst->length};
    }
    inline std::u16string_view to_u16string_view(Il2CppString const* inst) {
        return {inst->chars, inst->chars + inst->length};
    }

    Il2CppString* alloc_str(std::string_view str);
    Il2CppString* alloc_str(std::u16string_view str);

    /// @brief Allocates a new il2cpp string holding `lhs` followed by `rhs`.
    /// UTF-8 inputs are converted as by `convstr`, so those overloads throw `utf8::exception` on malformed UTF-8;
    /// the UTF-16 and il2cpp string overloads are noexcept.
    /// If one side is null, returns a copy of the other; if both are null, returns null.
    Il2CppString* strappend(std::string_view const lhs, Il2CppString const* rhs);
    Il2CppString* strappend(std::u16string_view const lhs, Il2CppString const* rhs) noexcept;
    Il2CppString* strappend(Il2CppString const* lhs, std::string_view const rhs);
    Il2CppString* strappend(Il2CppString const* lhs, std::u16string_view const rhs) noexcept;
    Il2CppString* strappend(Il2CppString const* lhs, Il2CppString const* rhs) noexcept;

    bool strcomp(Il2CppString const* lhs, std::string_view const rhs) noexcept;
    bool strcomp(Il2CppString const* lhs, std::u16string_view const rhs) noexcept;
    bool strcomp(Il2CppString const* lhs, Il2CppString const* rhs) noexcept;

    bool strless(Il2CppString const* lhs, std::string_view const rhs) noexcept;
    bool strless(Il2CppString const* lhs, std::u16string_view const rhs) noexcept;
    bool strless(Il2CppString const* lhs, Il2CppString const* rhs) noexcept;

    bool strstart(Il2CppString const* lhs, std::string_view const rhs) noexcept;
    bool strstart(Il2CppString const* lhs, std::u16string_view const rhs) noexcept;
    bool strstart(Il2CppString const* lhs, Il2CppString const* rhs) noexcept;

    bool strend(Il2CppString const* lhs, std::string_view const rhs) noexcept;
    bool strend(Il2CppString const* lhs, std::u16string_view const rhs) noexcept;
    bool strend(Il2CppString const* lhs, Il2CppString const* rhs) noexcept;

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
    // Throws utf8::exception if the literal is not valid UTF-8.
    ConstString(char const (&st)[sz]) { length = static_cast<int>(i2c::strs::convstr(st, chars, sz - 1)); }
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

    constexpr operator ptr() {
        if (!klass) {
            klass = i2c::functions::defaults->string_class;
        }
        return unsafe_cast();
    }

    constexpr operator const_ptr() const {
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
        return i2c::strs::strcomp(inst, rhs);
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
        return i2c::strs::strless(inst, rhs);
    }
    bool operator<(StringW const& rhs) const noexcept { return this->operator<(rhs.inst); }

    template <i2c::strs::convertible_to_il2cpp T>
    bool starts_with(T const& rhs) const noexcept {
        return i2c::strs::strstart(inst, rhs);
    }
    bool starts_with(StringW const& rhs) const noexcept { return starts_with(rhs.inst); }

    template <i2c::strs::convertible_to_il2cpp T>
    bool ends_with(T const& rhs) const noexcept {
        return i2c::strs::strend(inst, rhs);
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
