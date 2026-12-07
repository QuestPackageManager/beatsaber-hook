#include "stringw.hpp"

#include "tests.hpp"

static_assert(i2c::type_check::full_class<Il2CppString*>);
static_assert(i2c::type_check::ptr_ref_type<Il2CppString*>);

static_assert(i2c::type_check::full_class<StringW>);
static_assert(i2c::type_check::wrapper_ref_type<StringW>);

// convstr reports errors as results; appending UTF-16 / il2cpp strings can't fail; appending UTF-8 can throw.
static_assert(noexcept(std::declval<StringW>() + std::declval<StringW>()));
static_assert(noexcept(std::declval<StringW>() + std::u16string_view()));
static_assert(!noexcept(std::declval<StringW>() + std::string_view()));
static_assert(noexcept(i2c::strs::convstr(static_cast<char16_t const*>(nullptr), static_cast<char*>(nullptr), 0, 0)));
static_assert(noexcept(i2c::strs::convstr(static_cast<char const*>(nullptr), static_cast<char16_t*>(nullptr), 0, 0)));

TEST(stringw) {
    LOG_OK("Starting StringW tests");

    StringW s1("hello");
    StringW s2(" world");
    auto s3 = s1 + s2;
    LOG_OK("s1 -> {} | s2 -> {} | s3 -> {}", s1, s2, s3);

    LOG_OK("s3.starts_with('he') -> {} | s3.ends_with('ld') -> {}", s3.starts_with("he"), s3.ends_with("ld"));

    // concatenation with std::string
    StringW s4 = s3 + std::string("!");
    LOG_OK("s4 -> {}", s4);

    // Test operator+=
    StringW s5 = "test";
    s5 += "ing";
    LOG_OK("s5 after += 'ing' -> {}", s5);

    // Test comparisons
    StringW s6("abc");
    StringW s7("def");
    LOG_OK("s6 == 'abc' -> {}", s6 == "abc");
    LOG_OK("s6 < s7 -> {}", s6 < s7);
    LOG_OK("s7 < s6 -> {}", s7 < s6);

    // Test starts_with and ends_with with different types
    LOG_OK("s3.starts_with(StringW('hel')) -> {}", s3.starts_with(StringW("hel")));
    LOG_OK("s3.ends_with(std::string('ld')) -> {}", s3.ends_with(std::string("ld")));

    // Test operator[]
    LOG_OK("s3[0] -> {}", static_cast<char>(s3[0]));
    LOG_OK("s3[4] -> {}", static_cast<char>(s3[4]));

    // Test iterators
    LOG_OK("Iterating s3:");
    for (auto ch : s3) {
        LOG_OK("  {}", static_cast<char>(ch));
    }

    // Test conversions
    std::string std_str = s3;
    std::u16string u16_str = s3;
    std::u16string_view u16_view = s3;
    LOG_OK("std::string conversion: {}", std_str);
    LOG_OK("std::u16string size: {}", u16_str.size());
    LOG_OK("std::u16string_view size: {}", u16_view.size());

    // Test span operators
    auto span = static_cast<std::span<Il2CppChar>>(s3);
    LOG_OK("span size: {}", span.size());

    // Test const variants
    StringW const const_s("const");
    LOG_OK("const_s == 'const' -> {}", const_s == "const");
    LOG_OK("const_s.starts_with('con') -> {}", const_s.starts_with("con"));
    LOG_OK("const_s.ends_with('st') -> {}", const_s.ends_with("st"));
    LOG_OK("const_s[0] -> {}", static_cast<char>(const_s[0]));

    // Test empty string
    StringW empty("");
    LOG_OK("empty string size: {}", empty ? std::string(empty).size() : 0);

    // Test nullptr
    StringW null_str(nullptr);
    LOG_OK("null_str is null: {}", !null_str);

    // Test assignment
    null_str = empty;
    null_str = const_s;
    null_str = std::move(empty);
    null_str = nullptr;
}

// Regression tests for the UTF-8 <-> UTF-16 conversions: correct lengths for non-ASCII, convstr reporting malformed
// input and too-small buffers as i2c::result errors, and the il2cpp-facing APIs throwing on malformed input.
TEST(stringw_utf_conversion) {
    bool ok = true;
    auto check = [&](bool cond, std::string_view what) {
        if (!cond) {
            ok = false;
            LOG_FAIL("stringw_utf_conversion: {}", what);
        }
    };

    // Non-ASCII + surrogate pair round trip: 2-, 3- and 4-byte UTF-8 sequences.
    std::string const mixed = "h\xC3\xA9llo \xE2\x82\xAC \xF0\x9F\x98\x80";  // "héllo € 😀"
    StringW mixed_w(mixed);
    check(mixed_w.size() == 10, "StringW length of mixed string");
    check(static_cast<std::string>(mixed_w) == mixed, "UTF-8 round trip of mixed string");

    // strappend with non-ASCII UTF-8 on the left: no '\0' gap between the halves, exact length.
    StringW left = std::string("\xC3\xA9\xC3\xA9") + StringW("x");  // "ééx"
    check(left.size() == 3, "non-ASCII lhs strappend length");
    check(static_cast<std::u16string_view>(left) == u"ééx", "non-ASCII lhs strappend content");

    // strappend with non-ASCII UTF-8 on the right: no trailing '\0's, exact length.
    StringW right = StringW("x") + std::string("\xC3\xA9\xC3\xA9");  // "xéé"
    check(right.size() == 3, "non-ASCII rhs strappend length");
    check(static_cast<std::u16string_view>(right) == u"xéé", "non-ASCII rhs strappend content");

    // Malformed UTF-8 is an error result from convstr, never an exception.
    // \xFF is never valid; \xE2\x82 is truncated; \xC0\xAF is overlong; \xED\xA0\x80 is an encoded surrogate.
    {
        char16_t out[8];
        for (std::string_view bad : {"\xFF", "b\xE2\x82", "\xC0\xAF" "x", "\xED\xA0\x80" "x"}) {
            check(!i2c::strs::convstr(bad.data(), out, static_cast<int>(bad.size())).has_value(), "malformed UTF-8 returns an error");
        }
    }

    // The il2cpp-facing APIs throw on malformed UTF-8, whichever side it's on and whether or not the other side is
    // null (catch std::exception: typed catches of i2c::trace_exception don't match across .so boundaries).
    {
        auto throws = [](auto&& f) {
            try {
                f();
            } catch (std::exception const&) {
                return true;
            }
            return false;
        };
        check(throws([] { (void) (StringW("a") + std::string("\xFF" "b")); }), "malformed UTF-8 rhs strappend throws");
        check(throws([] { (void) (std::string("\xFF" "b") + StringW("a")); }), "malformed UTF-8 lhs strappend throws");
        check(throws([] { (void) (StringW(nullptr) + std::string("\xFF")); }), "null lhs + malformed UTF-8 throws");
        check(throws([] { (void) (StringW("") + std::string("\xFF")); }), "empty lhs + malformed UTF-8 throws");
        check(throws([] { ConstString bad("\xFF"); }), "ConstString with malformed UTF-8 throws");
        // Valid UTF-8 with a null other side still works.
        StringW from_null = StringW(nullptr) + std::string("\xC3\xA9");
        check(from_null && static_cast<std::u16string_view>(from_null) == u"\u00E9", "null lhs + valid UTF-8");
    }

    // A view with null data() is a null string: null + null is null, null + string is a copy of the string.
    {
        check(i2c::strs::to_u16string_view(static_cast<Il2CppString const*>(nullptr)).data() == nullptr, "to_u16string_view(null) is a null view");
        StringW null_w(nullptr);
        check(!(null_w + std::string_view()), "null + null UTF-8 view is null");
        check(!(null_w + std::u16string_view()), "null + null UTF-16 view is null");
        check(!(std::string_view() + null_w), "null UTF-8 view + null is null");
        check(!(std::u16string_view() + null_w), "null UTF-16 view + null is null");
        StringW abc("abc");
        StringW copy8 = abc + std::string_view();
        StringW copy16 = std::u16string_view() + abc;
        check(copy8 && copy8 == "abc", "string + null UTF-8 view copies the string");
        check(copy16 && copy16 == "abc", "null UTF-16 view + string copies the string");
        // A non-null empty view is an empty string, not null.
        StringW empty_w = null_w + std::string_view("", 0);
        check(empty_w && empty_w.size() == 0, "null + empty (non-null) view is an empty string");
    }

    {
        // Longer than strappend's 256-unit stack buffer, so the heap path is used; non-ASCII so bytes != units.
        std::string long_utf8;
        for (int i = 0; i < 200; i++) long_utf8 += "\xC3\xA9";  // 400 bytes, 200 units
        StringW long_w = StringW("x") + long_utf8;
        check(long_w.size() == 201 && long_w[200] == u'\u00E9', "long non-ASCII strappend (heap buffer)");
        StringW long_l = long_utf8 + StringW("x");
        check(long_l.size() == 201 && long_l[200] == u'x', "long non-ASCII lhs strappend (heap buffer)");
    }

    // Unpaired surrogates are UB (see convstr's warning), so only check that nothing crashes and any output stays
    // within the documented bound. (convstr itself is noexcept; see the static_asserts at the top.) A valid pair on its
    // own still converts.
    {
        char16_t const lone[] = {u'a', 0xD800, u'b', 0xDC00, u'c', 0xD800};
        // to_string may throw for them (it currently does); otherwise the output must stay within the bound.
        try {
            std::string lone_s = StringW(std::u16string_view(lone, 6));
            check(lone_s.size() <= 6 * i2c::strs::max_utf8_per_utf16, "lone surrogates stay within size bound");
        } catch (std::exception const&) {
        }
        char16_t const pair[] = {0xD83D, 0xDE00};
        check(static_cast<std::string>(StringW(std::u16string_view(pair, 2))) == "\xF0\x9F\x98\x80", "valid surrogate pair converts");
    }

    // A buffer below the worst case (isz units / isz * 3 bytes) is rejected up front, even if the text would fit,
    // and nothing is written.
    {
        char16_t const src[] = {0x00E9, 0xD83D, 0xDE00};  // "é😀" = 6 UTF-8 bytes; worst case 9
        char out[10];
        std::memset(out, '#', sizeof(out));
        check(!i2c::strs::convstr(src, out, 3, 8).has_value() && out[0] == '#', "UTF-16 -> UTF-8 below worst case fails untouched");
        check(i2c::strs::convstr(src, out, 3, 9) == 6u && out[6] == '#', "UTF-16 -> UTF-8 worst-case buffer works");
    }
    {
        char const src[] = "a\xF0\x9F\x98\x80";  // "a😀" = 3 UTF-16 units; worst case 5
        char16_t out[6] = {u'#', u'#', u'#', u'#', u'#', u'#'};
        check(!i2c::strs::convstr(src, out, 5, 4).has_value() && out[0] == u'#', "UTF-8 -> UTF-16 below worst case fails untouched");
        check(i2c::strs::convstr(src, out, 5, 5) == 3u && out[3] == u'#', "UTF-8 -> UTF-16 worst-case buffer works");
    }

    // Edge cases: empty / null input write nothing and succeed; zero capacity with real input fails.
    char16_t untouched = u'#';
    check(i2c::strs::convstr(static_cast<char const*>(nullptr), &untouched, 0, 1) == 0u && untouched == u'#', "null UTF-8 input");
    check(i2c::strs::convstr("", &untouched, 0, 0) == 0u, "empty UTF-8 input with zero capacity");
    check(!i2c::strs::convstr("abc", &untouched, 3, 0).has_value() && untouched == u'#', "zero-capacity UTF-16 output fails");

    // ConstString from a non-ASCII literal: length is the UTF-16 length, and the view excludes the terminator.
    static ConstString const_e("\xC3\xA9t\xC3\xA9");  // "été"
    check(static_cast<std::u16string_view>(const_e) == u"été", "ConstString non-ASCII view");
    check(static_cast<StringW>(static_cast<Il2CppString*>(const_e)).size() == 3, "ConstString non-ASCII length");
    // ConstString's std::string/u16string/wstring conversions go through the const-pointer to_* overloads.
    check(static_cast<std::string>(const_e) == "\xC3\xA9t\xC3\xA9", "ConstString to std::string");
    check(static_cast<std::u16string>(const_e) == u"\u00E9t\u00E9", "ConstString to std::u16string");
    check(static_cast<std::wstring>(const_e).size() == 3, "ConstString to std::wstring");

    // A null il2cpp string converts to empty strings instead of being dereferenced.
    check(i2c::strs::to_string(nullptr).empty() && i2c::strs::to_u16string(nullptr).empty() && i2c::strs::to_wstring(nullptr).empty(),
          "to_* converters on null");
    check(static_cast<std::string>(StringW(nullptr)).empty(), "StringW(nullptr) to std::string");

    if (ok) {
        LOG_OK("stringw_utf_conversion passed");
    }
}

// Edge cases for strcomp / strless / strstart / strend (rewritten on std::equal / std::lexicographical_compare).
TEST(stringw_comparisons) {
    bool ok = true;
    auto check = [&](bool cond, std::string_view what) {
        if (!cond) {
            ok = false;
            LOG_FAIL("stringw_comparisons: {}", what);
        }
    };
    using namespace i2c::strs;
    using sv = std::u16string_view;

    StringW abc("abc");
    StringW empty("");
    Il2CppString const* null_str = nullptr;

    check(strcomp(abc, sv(u"abc")) && !strcomp(abc, sv(u"ab")) && !strcomp(abc, sv(u"abcd")), "strcomp lengths");
    check(strcomp(null_str, null_str) && !strcomp(abc, null_str) && !strcomp(null_str, sv(u"")), "strcomp null");
    check(strcomp(empty, sv(u"")), "strcomp empty");

    check(strless(abc, sv(u"abd")) && !strless(abc, sv(u"abb")), "strless first difference");
    check(strless(abc, sv(u"abcd")) && !strless(abc, sv(u"ab")) && !strless(abc, sv(u"abc")), "strless prefix");
    check(strless(null_str, sv(u"")) && !strless(abc, null_str), "strless null");

    check(strstart(abc, sv(u"")) && strstart(abc, sv(u"ab")) && strstart(abc, sv(u"abc")), "strstart match");
    check(!strstart(abc, sv(u"abcd")) && !strstart(abc, sv(u"b")) && !strstart(null_str, sv(u"")), "strstart mismatch");

    // strend used to compute rhs.data() - 1; empty and full-length suffixes exercise both ends.
    check(strend(abc, sv(u"")) && strend(abc, sv(u"bc")) && strend(abc, sv(u"abc")), "strend match");
    check(!strend(abc, sv(u"xabc")) && !strend(abc, sv(u"b")) && !strend(null_str, sv(u"")), "strend mismatch");
    check(strend(empty, sv(u"")) && !strend(abc, null_str), "strend empty / null");

    // StringW converts UTF-8 operands to UTF-16 before comparing, so non-ASCII text matches.
    StringW accented("h\xC3\xA9llo \xF0\x9F\x98\x80");  // "héllo 😀"
    check(accented == "h\xC3\xA9llo \xF0\x9F\x98\x80", "StringW == non-ASCII UTF-8");
    check(accented == std::string("h\xC3\xA9llo \xF0\x9F\x98\x80"), "StringW == non-ASCII std::string");
    check(accented.starts_with("h\xC3\xA9") && accented.ends_with("\xF0\x9F\x98\x80"), "StringW starts/ends_with non-ASCII");
    check(StringW("\xC3\xA9") < "\xC3\xAA" && !(StringW("\xC3\xAA") < "\xC3\xA9"), "StringW < non-ASCII");
    // Length edge cases: valid UTF-8 of n bytes is ceil(n / 3) to n UTF-16 units.
    StringW euros("\xE2\x82\xAC\xE2\x82\xAC");  // "€€": 6 bytes, 2 units (the 3:1 edge)
    check(euros == "\xE2\x82\xAC\xE2\x82\xAC", "== at 3 bytes per unit");
    check(StringW("\xF0\x9F\x98\x80") == "\xF0\x9F\x98\x80", "== with a 4-byte character (2 units)");
    check(!(euros == "\xE2\x82\xAC") && !(euros == "abcdefg"), "== length mismatch in both directions");
    // Invalid UTF-8 never compares equal / less / prefix / suffix.
    check(!(abc == "\xFF") && !(abc < "\xFF") && !abc.starts_with("\xFF") && !abc.ends_with("\xFF"), "invalid UTF-8 compares false");
    // Long operands take detail::with_utf16's heap path.
    std::string long_utf8;
    for (int i = 0; i < 300; i++) long_utf8 += "\xC3\xA9";
    check(StringW(long_utf8) == long_utf8, "StringW == long non-ASCII UTF-8");

    // The deprecated std::string_view overloads still work for ASCII while they exist.
    // TODO: Delete this block together with the deprecated overloads (next major version, 10.0.0).
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    check(strcomp(abc, std::string_view("abc")) && strless(abc, std::string_view("abd")), "deprecated strcomp / strless (ASCII)");
    check(strstart(abc, std::string_view("ab")) && strend(abc, std::string_view("bc")), "deprecated strstart / strend (ASCII)");
#pragma clang diagnostic pop

    if (ok) {
        LOG_OK("stringw_comparisons passed");
    }
}
