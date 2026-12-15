#include "stringw.hpp"

#include "paper2_scotland2/string_convert.hpp"

#include <algorithm>

// UTF conversion through utfcpp's checked bulk converters. They report malformed input by throwing utf8::exception;
// that is caught here and returned as an i2c::result error, so no exception ever leaves this library (utfcpp's
// header-only exception types can't be caught by type across .so boundaries under scotland2).
namespace {
    /// Shared body of both convstr directions. The bulk converters write through a raw pointer with no bound, so the
    /// buffer must cover `worst_case` (the documented output bound for this input) before converting; then it cannot
    /// overflow. A utfcpp exception for malformed input is mapped to an error.
    template <typename T, typename It, typename F>
    i2c::result<std::size_t> convert_checked(F convert, It first, It last, T* outp, int osz, std::size_t worst_case, char const* unit) noexcept {
        // bound check first, so the buffer is guaranteed to be large enough for the conversion itself (the bulk converters write through a raw
        // pointer with no bound check).
        if (!outp || osz < 0 || static_cast<std::size_t>(osz) < worst_case) {
            return std::unexpected(fmt::format("Output buffer too small: must hold at least {} {}, has {}", worst_case, unit, osz));
        }
        try {
            return static_cast<std::size_t>(convert(first, last, outp) - outp);
        } catch (utf8::exception const& e) {
            return std::unexpected(fmt::format("Invalid input: {}", e.what()));
        }
    }
}  // namespace

i2c::result<std::size_t> i2c::strs::convstr(char const* inp, char16_t* outp, int isz, int osz) noexcept {
    if (!inp || isz <= 0) {
        return 0;
    }
    // Valid UTF-8 never needs more than one UTF-16 unit per byte.
    auto const n = static_cast<std::size_t>(isz);
    auto convert = [](auto first, auto last, auto out) {
        return utf8::utf8to16(first, last, out);
    };
    return convert_checked(convert, inp, inp + n, outp, osz, n, "UTF-16 code units");
}

i2c::result<std::size_t> i2c::strs::convstr(char const* inp, char16_t* outp, int sz) noexcept {
    // osz == sz always fits, so this only fails on malformed input.
    return convstr(inp, outp, sz, sz);
}

i2c::result<std::size_t> i2c::strs::convstr(char16_t const* inp, char* outp, int isz, int osz) noexcept {
    if (!inp || isz <= 0) {
        return 0;
    }
    // A BMP character is 3 bytes; a surrogate pair is 4 bytes for 2 units.
    auto const n = static_cast<std::size_t>(isz);
    auto convert = [](auto first, auto last, auto out) {
        return utf8::utf16to8(first, last, out);
    };
    return convert_checked(convert, inp, inp + n, outp, osz, n * max_utf8_per_utf16, "bytes");
}

Il2CppString* i2c::strs::alloc_str(std::string_view str) noexcept {
    functions::initialize();
    if (str.data() == nullptr) {
        return functions::string_new_len("", 0);
    }
    return functions::string_new_len(str.data(), str.size());
}
Il2CppString* i2c::strs::alloc_str(std::u16string_view str) noexcept {
    functions::initialize();
    if (str.data() == nullptr) {
        return functions::string_new_len("", 0);
    }
    return functions::string_new_utf16(str.data(), str.size());
}

/// Makes an il2cpp string whose contents are written by a caller-supplied "builder" (`fill`).
///
/// How a builder is used:
///   1. build_string gets a temporary, uninitialized UTF-16 buffer with room for `max_units` code units (on the stack
///      when short, otherwise on the heap; see detail::with_u16_buffer).
///   2. It calls `fill(buf)`. The builder writes the string's contents to the start of `buf`, never more than
///      `max_units` units, and returns how many units it actually wrote.
///   3. build_string copies exactly those units into a new il2cpp string with one string_new_utf16 call. The buffer
///      is then freed, so the builder must not keep `buf`.
///
/// Building in a temporary buffer costs one extra memcpy, but is much cheaper than allocating the il2cpp string up
/// front through String.CreateString via runtime_invoke (method lookup, boxed arguments).
template <typename F>
static Il2CppString* build_string(std::size_t const max_units, F&& fill) noexcept {
    auto make_string = [&](char16_t* buf) -> Il2CppString* {
        auto const len = fill(buf);  // the builder writes into buf and reports how much it wrote
        i2c::functions::initialize();
        return i2c::functions::string_new_utf16(buf, static_cast<int32_t>(len));
    };
    return i2c::strs::detail::with_u16_buffer(max_units, make_string);
}

/// Core of the strappend overloads. A view with null data() is a null string: null + null is null, and null + string
/// is a copy of the string.
static Il2CppString* append_views(std::u16string_view const lhs, std::u16string_view const rhs) noexcept {
    if (!lhs.data() && !rhs.data()) {
        return nullptr;
    }
    // Builder: copy lhs to the start of buf, then rhs right after it. Each std::ranges::copy returns (in .out) the end
    // of what it wrote, so the second copy starts where the first ended, and `end - buf` is the total length.
    auto builder = [&](char16_t* buf) -> std::ptrdiff_t {
        return std::ranges::copy(rhs, std::ranges::copy(lhs, buf).out).out - buf;
    };
    return build_string(lhs.size() + rhs.size(), builder);
}

Il2CppString* i2c::strs::strappend(std::u16string_view const lhs, Il2CppString const* rhs) noexcept {
    return append_views(lhs, to_u16string_view(rhs));
}
Il2CppString* i2c::strs::strappend(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return append_views(to_u16string_view(lhs), rhs);
}
Il2CppString* i2c::strs::strappend(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    return append_views(to_u16string_view(lhs), to_u16string_view(rhs));
}

bool i2c::strs::strcomp(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return lhs && std::equal(lhs->chars, lhs->chars + lhs->length, rhs.begin(), rhs.end());
}
bool i2c::strs::strcomp(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    if (lhs == rhs) {
        return true;
    }
    return rhs && strcomp(lhs, to_u16string_view(rhs));
}

// A null `lhs` is less than everything.
bool i2c::strs::strless(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return !lhs || std::lexicographical_compare(lhs->chars, lhs->chars + lhs->length, rhs.begin(), rhs.end());
}
bool i2c::strs::strless(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    // A string is never less than itself; this also covers both null.
    if (lhs == rhs) {
        return false;
    }
    return rhs && strless(lhs, to_u16string_view(rhs));
}

bool i2c::strs::strstart(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return lhs && static_cast<std::size_t>(lhs->length) >= rhs.size() && std::equal(rhs.begin(), rhs.end(), lhs->chars);
}
bool i2c::strs::strstart(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    // Every string starts with itself; two nulls are not a string, so null.
    if (lhs == rhs) {
        return lhs != nullptr;
    }
    return rhs && strstart(lhs, to_u16string_view(rhs));
}

bool i2c::strs::strend(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return lhs && static_cast<std::size_t>(lhs->length) >= rhs.size() && std::equal(rhs.begin(), rhs.end(), lhs->chars + lhs->length - rhs.size());
}
bool i2c::strs::strend(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    // Every string ends with itself; two nulls are not a string, so null.
    if (lhs == rhs) {
        return lhs != nullptr;
    }
    return rhs && strend(lhs, to_u16string_view(rhs));
}
