#include "stringw.hpp"

#include "members.hpp"
#include "paper2_scotland2/string_convert.hpp"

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
    return functions::string_new_utf16((Il2CppChar const*) str.data(), str.size());
}

static Il2CppString* create_string(int length) {
    // Why run this method here instead of using string_new_len?
    return i2c::run_method<Il2CppString*>(i2c::class_of<Il2CppString*>(), "CreateString", Il2CppChar('\0'), length);
}

/// Converts `str` to UTF-16 in a temporary buffer (on the stack when short) and returns `f(view of the result)`.
/// One conversion pass; `str.size()` units always fit, so the exact length comes from the conversion itself.
/// @throws i2c::trace_exception If `str` is not valid UTF-8.
template <typename F>
static Il2CppString* with_utf16(std::string_view const str, F&& f) {
    constexpr std::size_t stack_units = 256;
    auto convert = [&](char16_t* buf) {
        auto const len = i2c::strs::convstr(str.data(), buf, static_cast<int>(str.size()));
        if (!len) {
            throw i2c::trace_exception(len.error());
        }
        return f(std::u16string_view(buf, *len));
    };
    if (str.size() <= stack_units) {
        char16_t buf[stack_units];
        return convert(buf);
    }
    std::u16string buf(str.size(), u'\0');
    return convert(buf.data());
}

// A view with null data() is a null string, like a null Il2CppString*: these all defer to the
// (Il2CppString*, Il2CppString*) overload for it, so null + null is null and null + string is a copy of the string.
// Otherwise both UTF-8 overloads convert with convstr even when the other side is null (the UTF-16 overloads then handle
// the null), so malformed UTF-8 throws consistently instead of depending on whether the other operand was null.
Il2CppString* i2c::strs::strappend(std::string_view const lhs, Il2CppString const* rhs) {
    if (!lhs.data()) {
        return strappend(static_cast<Il2CppString const*>(nullptr), rhs);
    }
    return with_utf16(lhs, [&](std::u16string_view lhs16) { return strappend(lhs16, rhs); });
}
Il2CppString* i2c::strs::strappend(std::u16string_view const lhs, Il2CppString const* rhs) noexcept {
    if (!lhs.data()) {
        return strappend(static_cast<Il2CppString const*>(nullptr), rhs);
    }
    if (rhs) {
        int full_length = rhs->length + lhs.size();
        auto result = create_string(full_length);
        static_assert(sizeof(Il2CppChar) == sizeof(*lhs.data()));
        memcpy(result->chars, lhs.data(), lhs.size() * sizeof(*lhs.data()));
        auto past_first_string = result->chars + lhs.size();
        memcpy(past_first_string, rhs->chars, rhs->length * sizeof(Il2CppChar));
        return result;
    } else {
        return alloc_str(lhs);
    }
}
Il2CppString* i2c::strs::strappend(Il2CppString const* lhs, std::string_view const rhs) {
    if (!rhs.data()) {
        return strappend(lhs, static_cast<Il2CppString const*>(nullptr));
    }
    return with_utf16(rhs, [&](std::u16string_view rhs16) { return strappend(lhs, rhs16); });
}
Il2CppString* i2c::strs::strappend(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    if (!rhs.data()) {
        return strappend(lhs, static_cast<Il2CppString const*>(nullptr));
    }
    if (lhs) {
        int full_length = lhs->length + rhs.size();
        auto result = create_string(full_length);
        memcpy(result->chars, lhs->chars, lhs->length * sizeof(Il2CppChar));
        auto past_first_string = result->chars + lhs->length;
        static_assert(sizeof(Il2CppChar) == sizeof(*rhs.data()));
        memcpy(past_first_string, rhs.data(), rhs.size() * sizeof(*rhs.data()));
        return result;
    } else {
        return alloc_str(rhs);
    }
}
Il2CppString* i2c::strs::strappend(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    if (!lhs && !rhs) {
        return nullptr;
    }
    functions::initialize();
    if (!lhs && rhs) {
        return functions::string_new_utf16(rhs->chars, rhs->length);
    } else if (lhs && !rhs) {
        return functions::string_new_utf16(lhs->chars, lhs->length);
    } else {
        size_t full_length = lhs->length + rhs->length;
        auto result = create_string(full_length);
        memcpy(result->chars, lhs->chars, lhs->length * sizeof(Il2CppChar));
        auto past_first_string = result->chars + lhs->length;
        memcpy(past_first_string, rhs->chars, rhs->length * sizeof(*rhs->chars));
        return result;
    }
}

struct i2cstr_view {
    constexpr i2cstr_view(Il2CppString const* str) : val(str) {}

    constexpr Il2CppChar const* data() const { return val->chars; }
    constexpr size_t size() const { return static_cast<size_t>(val->length); }

    Il2CppString const* val;
};

static inline bool strcomp_impl(Il2CppString const* lhs, auto const& rhs) noexcept {
    if (!lhs || static_cast<size_t>(lhs->length) != rhs.size()) {
        return false;
    }

    Il2CppChar const* first = lhs->chars;
    auto const* second = rhs.data();
    Il2CppChar const* first_end = first + lhs->length;
    auto const* second_end = second + (int) rhs.size();

    while (first != first_end && second != second_end) {
        if (*first != *second) {
            return false;
        }
        first++;
        second++;
    }

    return first == first_end && second == second_end;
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
    } else if (!rhs) {
        return false;
    }
    return strcomp_impl(lhs, i2cstr_view(rhs));
}

static inline bool strless_impl(Il2CppString const* lhs, auto const& rhs) noexcept {
    if (!lhs) {
        return true;
    }

    Il2CppChar const* first = lhs->chars;
    auto const* second = rhs.data();
    Il2CppChar const* first_end = lhs->chars + lhs->length;
    auto const* second_end = rhs.data() + rhs.size();

    while (first != first_end && second != second_end) {
        if (*first != *second) {
            return *first < *second;
        }
        first++;
        second++;
    }
    // if we got here, and second is not second end, we had a shorter first, so it should be true
    // if second is the end, we are longer, so it should be false
    return second != second_end;
}

bool i2c::strs::strless(Il2CppString const* lhs, std::string_view const rhs) noexcept {
    return strless_impl(lhs, rhs);
}
bool i2c::strs::strless(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return strless_impl(lhs, rhs);
}
bool i2c::strs::strless(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    if (!rhs) {
        return false;
    }
    return strless_impl(lhs, i2cstr_view(rhs));
}

bool strstart_impl(Il2CppString const* lhs, auto const& rhs) noexcept {
    if (!lhs || static_cast<size_t>(lhs->length) < rhs.size()) {
        return false;
    }

    Il2CppChar const* first = lhs->chars;
    auto const* second = rhs.data();
    auto const* second_end = second + rhs.size();

    while (second != second_end) {
        if (*first != *second) {
            return false;
        }
        first++;
        second++;
    }
    // if we got through the entire string it was all equal, return true
    return true;
}

bool i2c::strs::strstart(Il2CppString const* lhs, std::string_view const rhs) noexcept {
    return strstart_impl(lhs, rhs);
}
bool i2c::strs::strstart(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return strstart_impl(lhs, rhs);
}
bool i2c::strs::strstart(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    if (!rhs) {
        return false;
    }
    return strstart_impl(lhs, i2cstr_view(rhs));
}

static inline bool strend_impl(Il2CppString const* lhs, auto const& rhs) noexcept {
    if (!lhs || static_cast<size_t>(lhs->length) < rhs.size()) {
        return false;
    }

    Il2CppChar const* first = lhs->chars + lhs->length - 1;
    auto const* second_begin = rhs.data() - 1;
    auto const* second = second_begin + rhs.size();

    while (second != second_begin) {
        if (*first != *second) {
            return false;
        }
        first--;
        second--;
    }
    // if we got through the entire string it was all equal, return true
    return true;
}

bool i2c::strs::strend(Il2CppString const* lhs, std::string_view const rhs) noexcept {
    return strend_impl(lhs, rhs);
}
bool i2c::strs::strend(Il2CppString const* lhs, std::u16string_view const rhs) noexcept {
    return strend_impl(lhs, rhs);
}
bool i2c::strs::strend(Il2CppString const* lhs, Il2CppString const* rhs) noexcept {
    if (!rhs) {
        return false;
    }
    return strend_impl(lhs, i2cstr_view(rhs));
}
