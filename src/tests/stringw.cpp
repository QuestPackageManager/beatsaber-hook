#include "stringw.hpp"

#include "tests.hpp"

static_assert(i2c::type_check::full_class<Il2CppString*>);
static_assert(i2c::type_check::ptr_ref_type<Il2CppString*>);

static_assert(i2c::type_check::full_class<StringW>);
static_assert(i2c::type_check::wrapper_ref_type<StringW>);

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

// Regression tests for the UTF-8 <-> UTF-16 conversions: bounded output, correct lengths for non-ASCII,
// and replacement (not throwing/terminating) on malformed input.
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
    check(i2c::strs::utf16_length(mixed) == 10, "utf16_length of mixed string");
    StringW mixed_w(mixed);
    check(mixed_w.size() == 10, "StringW length of mixed string");
    check(static_cast<std::string>(mixed_w) == mixed, "UTF-8 round trip of mixed string");
    check(i2c::strs::utf8_length(static_cast<std::u16string_view>(mixed_w)) == mixed.size(), "utf8_length of mixed string");

    // strappend with non-ASCII UTF-8 on the left: no '\0' gap between the halves, exact length.
    StringW left = std::string("\xC3\xA9\xC3\xA9") + StringW("x");  // "ééx"
    check(left.size() == 3, "non-ASCII lhs strappend length");
    check(static_cast<std::u16string_view>(left) == u"ééx", "non-ASCII lhs strappend content");

    // strappend with non-ASCII UTF-8 on the right: no trailing '\0's, exact length.
    StringW right = StringW("x") + std::string("\xC3\xA9\xC3\xA9");  // "xéé"
    check(right.size() == 3, "non-ASCII rhs strappend length");
    check(static_cast<std::u16string_view>(right) == u"xéé", "non-ASCII rhs strappend content");

    auto throws = [](auto&& f) {
        try {
            f();
        } catch (std::exception const&) {
            return true;
        }
        return false;
    };

    // Malformed UTF-8 is rejected (utf8::exception), never repaired. \xFF is never valid; \xE2\x82 is truncated.
    check(throws([] { (void) (StringW("a") + std::string("\xFF")); }), "invalid UTF-8 lead byte throws");
    check(throws([] { (void) (StringW("a") + std::string("b\xE2\x82")); }), "truncated UTF-8 sequence throws");
    check(throws([] { (void) i2c::strs::utf16_length("\xC0\xAF"); }), "overlong UTF-8 throws");

    // Lone surrogates are legal in C# strings but not supported (see convstr's warning): converting them throws.
    {
        char16_t const lone_high[] = {u'a', 0xD800, u'b'};
        char16_t const lone_low[] = {u'a', 0xDC00};
        char16_t const high_at_end[] = {u'a', 0xD800};
        check(throws([&] { (void) static_cast<std::string>(StringW(std::u16string_view(lone_high, 3))); }), "lone high surrogate throws");
        check(throws([&] { (void) static_cast<std::string>(StringW(std::u16string_view(lone_low, 2))); }), "lone low surrogate throws");
        check(throws([&] { (void) i2c::strs::utf8_length(std::u16string_view(high_at_end, 2)); }), "trailing high surrogate throws");
    }

    // The UTF-16 / il2cpp string append paths can't fail, so they stay noexcept.
    static_assert(noexcept(std::declval<StringW>() + std::declval<StringW>()));
    static_assert(noexcept(std::declval<StringW>() + std::u16string_view()));
    static_assert(!noexcept(std::declval<StringW>() + std::string_view()));

    // A too-small output buffer throws (i2c::trace_exception) instead of truncating, and is never written past osz.
    {
        char16_t const src[] = {0x00E9, 0xD83D, 0xDE00};  // "é😀" = 2 + 4 UTF-8 bytes
        char out[8];
        std::memset(out, '#', sizeof(out));
        check(throws([&] { i2c::strs::convstr(src, out, 3, 4); }), "UTF-16 -> UTF-8 throws when output too small");
        check(out[4] == '#', "UTF-16 -> UTF-8 does not write past osz");
        check(i2c::strs::convstr(src, out, 3, 6) == 6, "UTF-16 -> UTF-8 exact-size buffer fits");
    }
    {
        char const src[] = "a\xF0\x9F\x98\x80";  // "a😀" = 1 + 2 UTF-16 units
        char16_t out[4] = {u'#', u'#', u'#', u'#'};
        check(throws([&] { i2c::strs::convstr(src, out, 5, 2); }), "UTF-8 -> UTF-16 throws when output too small");
        check(out[2] == u'#', "UTF-8 -> UTF-16 does not write past osz");
        check(i2c::strs::convstr(src, out, 5, 3) == 3, "UTF-8 -> UTF-16 exact-size buffer fits");
    }

    // Edge cases: empty / null input write nothing and don't throw; zero capacity with real input throws.
    char16_t untouched = u'#';
    check(i2c::strs::convstr(static_cast<char const*>(nullptr), &untouched, 0, 1) == 0 && untouched == u'#', "null UTF-8 input");
    check(i2c::strs::convstr("", &untouched, 0, 0) == 0, "empty UTF-8 input with zero capacity");
    check(throws([&] { i2c::strs::convstr("abc", &untouched, 3, 0); }) && untouched == u'#', "zero-capacity UTF-16 output throws");

    // ConstString from a non-ASCII literal: length is the UTF-16 length, and the view excludes the terminator.
    static ConstString const_e("\xC3\xA9t\xC3\xA9");  // "été"
    check(static_cast<std::u16string_view>(const_e) == u"été", "ConstString non-ASCII view");
    check(static_cast<StringW>(static_cast<Il2CppString*>(const_e)).size() == 3, "ConstString non-ASCII length");

    if (ok) {
        LOG_OK("stringw_utf_conversion passed");
    }
}
