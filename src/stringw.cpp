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
///      `max_units` units, and returns how many units it actually wrote, or an error if it could not write them (only
///      malformed UTF-8 can). That count can be fewer than `max_units`: a UTF-8 operand is sized by its byte count but
///      usually converts to fewer UTF-16 units.
///   3. build_string copies exactly those units into a new il2cpp string with one string_new_utf16 call. The buffer
///      is then freed, so the builder must not keep `buf`.
/// A failed builder means no string is created; the error is returned, never thrown, so this stays usable from the
/// `noexcept` functions libbeatsaber-hook.so exports.
///
/// Building in a temporary buffer costs one extra memcpy, but is much cheaper than allocating the il2cpp string up
/// front through String.CreateString via runtime_invoke (method lookup, boxed arguments).
template <typename F>
static i2c::result<Il2CppString*> build_string(std::size_t const max_units, F&& fill) noexcept {
    auto make_string = [&](char16_t* buf) -> i2c::result<Il2CppString*> {
        auto const len = fill(buf);  // the builder writes into buf and reports how much it wrote
        if (!len) {
            return std::unexpected(std::move(len).error());
        }
        i2c::functions::initialize();
        return i2c::functions::string_new_utf16(buf, static_cast<int32_t>(*len));
    };
    // The builder is called with a temporary buffer of max_units code units. The buffer is only valid during the call.
    return i2c::strs::detail::with_u16_buffer(max_units, make_string);
}

/// Converts UTF-8 `str` into `out` (which must have room for `str.size()` units) and returns the end of the output,
/// or the conversion error if `str` is not valid UTF-8.
static i2c::result<char16_t*> convert_to(std::string_view const str, char16_t* out) noexcept {
    auto const len = i2c::strs::convstr(str.data(), out, static_cast<int>(str.size()));
    if (!len) {
        return std::unexpected(std::move(len).error());
    }
    return out + *len;
}

/// Core of the strappend overloads. A view with null data() is a null string: null + null is null, and null + string
/// is a copy of the string. Copying two UTF-16 ranges cannot fail, so the error of the returned result is unreachable
/// here; the UTF-8 overloads propagate a real one.
static i2c::result<Il2CppString*> append_views(std::u16string_view const lhs, std::u16string_view const rhs) noexcept {
    if (!lhs.data() && !rhs.data()) {
        return nullptr;
    }
    // Builder: copy lhs to the start of buf, then rhs right after it. Each std::ranges::copy returns (in .out) the end
    // of what it wrote, so the second copy starts where the first ended, and `end - buf` is the total length.
    auto builder = [&](char16_t* buf) -> i2c::result<std::ptrdiff_t> {
        return std::ranges::copy(rhs, std::ranges::copy(lhs, buf).out).out - buf;
    };
    return build_string(lhs.size() + rhs.size(), builder);
}

// The UTF-8 overloads convert straight into the joined buffer. They convert even when the other side is null (it then
// contributes nothing), so malformed UTF-8 is reported regardless of the other operand. A null UTF-8 view is a null
// string.
i2c::result<Il2CppString*> i2c::strs::try_strappend(std::string_view const lhs, Il2CppString const* rhs) noexcept {
    auto const rhs16 = to_u16string_view(rhs);
    if (!lhs.data()) {
        return append_views({}, rhs16);
    }
    // Builder: convert lhs (UTF-8) to the start of buf, then copy rhs16 right after the converted text. lhs needs at most
    // lhs.size() units, so lhs.size() + rhs16.size() always fits; convert_to returns where the conversion ended.
    auto builder = [&](char16_t* buf) -> i2c::result<std::ptrdiff_t> {
        auto const end = convert_to(lhs, buf);
        if (!end) {
            return std::unexpected(std::move(end).error());
        }
        return std::ranges::copy(rhs16, *end).out - buf;
    };
    return build_string(lhs.size() + rhs16.size(), builder);
}
Il2CppString* i2c::strs::strappend(std::u16string_view const lhs, Il2CppString const* rhs) noexcept {
    return append_views(lhs, to_u16string_view(rhs)).value_or(nullptr);
}
i2c::result<Il2CppString*> i2c::strs::try_strappend(Il2CppString const* lhs, std::string_view const rhs) noexcept {
    auto const lhs16 = to_u16string_view(lhs);
    if (!rhs.data()) {
        return append_views(lhs16, {});
    }
    // Builder: copy lhs16 to the start of buf, then convert rhs (UTF-8) right after it. rhs needs at most rhs.size()
    // units, so lhs16.size() + rhs.size() always fits; convert_to returns where the conversion ended.
    auto builder = [&](char16_t* buf) -> i2c::result<std::ptrdiff_t> {
        auto const end = convert_to(rhs, std::ranges::copy(lhs16, buf).out);
        if (!end) {
            return std::unexpected(std::move(end).error());
        }
        return *end - buf;
    };
    return build_string(lhs16.size() + rhs.size(), builder);
}
Il2CppString* i2c::strs::strappend(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return append_views(to_u16string_view(lhs), rhs).value_or(nullptr);
}
Il2CppString* i2c::strs::strappend(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    return append_views(to_u16string_view(lhs), to_u16string_view(rhs)).value_or(nullptr);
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
