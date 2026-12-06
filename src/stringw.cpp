#include "stringw.hpp"

#include "members.hpp"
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

Il2CppString* i2c::strs::alloc_str(std::string_view str) {
    functions::initialize();
    if (str.data() == nullptr) {
        return functions::string_new_len("", 0);
    }
    return functions::string_new_len(str.data(), str.size());
}
Il2CppString* i2c::strs::alloc_str(std::u16string_view str) {
    functions::initialize();
    if (str.data() == nullptr) {
        return functions::string_new_len("", 0);
    }
    return functions::string_new_utf16(str.data(), str.size());
}

static Il2CppString* create_string(int length) {
    // Why run this method here instead of using string_new_len?
    return i2c::run_method<Il2CppString*>(i2c::class_of<Il2CppString*>(), "CreateString", Il2CppChar('\0'), length);
}

/// Core of every strappend overload. A view with null data() is a null string: null + null is null, and null + string
/// is a copy of the string.
static Il2CppString* append_views(std::u16string_view const lhs, std::u16string_view const rhs) noexcept {
    if (!lhs.data()) {
        return rhs.data() ? i2c::strs::alloc_str(rhs) : nullptr;
    }
    if (!rhs.data()) {
        return i2c::strs::alloc_str(lhs);
    }
    auto result = create_string(static_cast<int>(lhs.size() + rhs.size()));
    std::copy(rhs.begin(), rhs.end(), std::copy(lhs.begin(), lhs.end(), result->chars));
    return result;
}

/// Converts `str` to UTF-16 and returns `f(view)` (a null view for a null `str`).
/// @throws i2c::trace_exception If `str` is not valid UTF-8.
template <typename F>
static Il2CppString* with_utf16(std::string_view const str, F&& f) {
    return i2c::strs::detail::with_utf16(str, [&](i2c::result<std::u16string_view> const& str16) {
        if (!str16) {
            throw i2c::trace_exception(str16.error());
        }
        return f(*str16);
    });
}

// The UTF-8 overloads always convert with convstr, even when the other side is null, so malformed UTF-8 throws
// regardless of the other operand.
Il2CppString* i2c::strs::strappend(std::string_view const lhs, Il2CppString const* rhs) {
    return with_utf16(lhs, [&](std::u16string_view lhs16) { return append_views(lhs16, to_u16string_view(rhs)); });
}
Il2CppString* i2c::strs::strappend(std::u16string_view const lhs, Il2CppString const* rhs) noexcept {
    return append_views(lhs, to_u16string_view(rhs));
}
Il2CppString* i2c::strs::strappend(Il2CppString const* lhs, std::string_view const rhs) {
    return with_utf16(rhs, [&](std::u16string_view rhs16) { return append_views(to_u16string_view(lhs), rhs16); });
}
Il2CppString* i2c::strs::strappend(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return append_views(to_u16string_view(lhs), rhs);
}
Il2CppString* i2c::strs::strappend(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    return append_views(to_u16string_view(lhs), to_u16string_view(rhs));
}

// The comparisons below work per element, so a std::string_view operand is compared byte by byte against UTF-16 code
// units (not decoded); that only matches for ASCII. Those overloads are deprecated in the header for that reason.
// TODO: Remove the deprecated std::string_view overloads of strcomp/strless/strstart/strend in the next major version (10.0.0). Then the *_impl
// helpers only need a std::u16string_view rhs.

static bool strcomp_impl(Il2CppString const* lhs, auto const& rhs) noexcept {
    return lhs && std::equal(lhs->chars, lhs->chars + lhs->length, rhs.begin(), rhs.end());
}

bool i2c::strs::strcomp(Il2CppString const* lhs, std::string_view const rhs) noexcept {
    return strcomp_impl(lhs, rhs);
}
bool i2c::strs::strcomp(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return strcomp_impl(lhs, rhs);
}
bool i2c::strs::strcomp(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    if (lhs == rhs) {
        return true;
    }
    return rhs && strcomp_impl(lhs, to_u16string_view(rhs));
}

/// A null `lhs` is less than everything.
static bool strless_impl(Il2CppString const* lhs, auto const& rhs) noexcept {
    return !lhs || std::lexicographical_compare(lhs->chars, lhs->chars + lhs->length, rhs.begin(), rhs.end());
}

bool i2c::strs::strless(Il2CppString const* lhs, std::string_view const rhs) noexcept {
    return strless_impl(lhs, rhs);
}
bool i2c::strs::strless(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return strless_impl(lhs, rhs);
}
bool i2c::strs::strless(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    return rhs && strless_impl(lhs, to_u16string_view(rhs));
}

static bool strstart_impl(Il2CppString const* lhs, auto const& rhs) noexcept {
    return lhs && static_cast<std::size_t>(lhs->length) >= rhs.size() && std::equal(rhs.begin(), rhs.end(), lhs->chars);
}

bool i2c::strs::strstart(Il2CppString const* lhs, std::string_view const rhs) noexcept {
    return strstart_impl(lhs, rhs);
}
bool i2c::strs::strstart(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return strstart_impl(lhs, rhs);
}
bool i2c::strs::strstart(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    return rhs && strstart_impl(lhs, to_u16string_view(rhs));
}

static bool strend_impl(Il2CppString const* lhs, auto const& rhs) noexcept {
    return lhs && static_cast<std::size_t>(lhs->length) >= rhs.size() && std::equal(rhs.begin(), rhs.end(), lhs->chars + lhs->length - rhs.size());
}

bool i2c::strs::strend(Il2CppString const* lhs, std::string_view const rhs) noexcept {
    return strend_impl(lhs, rhs);
}
bool i2c::strs::strend(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return strend_impl(lhs, rhs);
}
bool i2c::strs::strend(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    return rhs && strend_impl(lhs, to_u16string_view(rhs));
}
