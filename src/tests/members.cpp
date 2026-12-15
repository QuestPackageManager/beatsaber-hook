#include "members.hpp"

#include "stringw.hpp"
#include "tests.hpp"
#include "valuew.hpp"

#include <cmath>
#include <cstring>

TEST(basic_creation_and_methods) {
    LOG_OK("Starting basic creation & method tests");

    // Create a System.Object instance and call ToString()
    try {
        auto obj = i2c::new_ctor({"System", "Object"});
        LOG_OK("Created System.Object: {}", fmt::ptr(obj));
        auto str = i2c::run_method<StringW>(obj, "ToString");
        LOG_OK("Object.ToString() returned object ptr: {}", fmt::ptr(str.convert()));
    } catch (i2c::trace_exception const& e) {
        LOG_FAIL("Object.ToString() test failed: {}", e.what());
    }

    auto res = i2c::new_ctor<i2c::result<Il2CppObject*>>();
    if (res) {
        LOG_OK("Created System.Object (with result): {}", fmt::ptr(res.value()));
    } else {
        LOG_FAIL("System.Object creation failed (with result): {}", res.error());
    }

    // String.Concat test
    try {
        StringW s1("Hello ");
        StringW s2("World");

        auto concat = i2c::run_method<StringW>({"System", "String"}, "Concat", s1, s2);
        LOG_OK("String.Concat succeeded, result ptr: {}", fmt::ptr(concat.convert()));
    } catch (i2c::trace_exception const& e) {
        LOG_FAIL("String.Concat failed: {}", e.what());
    }
}

// Test invoking a C# method that will throw and using exception handling
TEST(runmethodrethrow_on_throwing_method) {
    LOG_OK("Starting exception handling tests (invoke C# method that throws)");

    try {
        // System.Int32.Parse will throw FormatException for non-numeric input
        auto val = i2c::run_method<int>({"System", "Int32"}, "Parse", StringW("notanint"));
        LOG_FAIL("Unexpected success from Int32.Parse, value: {}", val);
    } catch (i2c::trace_exception const& e) {
        LOG_OK("Caught exception from Int32.Parse: {}", e.what());
    }
}

// Test invoking a C# method that will throw and using result ypetype
TEST(runmethod_with_result_on_throwing_method) {
    LOG_OK("Starting exception handling tests (invoke C# method that throws)");

    // System.Int32.Parse will throw FormatException for non-numeric input
    auto val = i2c::run_method<i2c::result<int>>({"System", "Int32"}, "Parse", StringW("notanint"));
    if (val) {
        LOG_FAIL("Unexpected valid result from Int32.Parse, value: {}", val.value());
    } else {
        LOG_OK("Got error from Int32.Parse: {}", val.error());
    }
}

TEST(get_set_field_on_non_generic) {
    LOG_OK("Starting non-generic get/set field test");

    try {
        // We'll try System.Text.StringBuilder as a common non-generic runtime type with int fields
        auto instance = i2c::new_ctor({"System.Text", "StringBuilder"});

        // Candidate field names (common variants across runtimes)
        char const* field_candidates[] = {"m_MaxCapacity", "m_ChunkLength", "m_capacity", "m_ChunkOffset"};

        for (auto const& f_name : field_candidates) {
            try {
                auto val = i2c::get_field<int>(instance, f_name);
                LOG_OK("Read field '{}' -> {}", f_name, val);
                // Try setting it to val+1 (defensive)
                i2c::set_field(instance, f_name, val + 1);
                LOG_OK("Successfully set field '{}' -> {}", f_name, val + 1);
                auto new_val = i2c::get_field<int>(instance, f_name);
                LOG_OK("Read back field '{}' -> {}", f_name, new_val);
                return;  // done with first successful candidate
            } catch (i2c::trace_exception const&) {
                // Field not found, try next one
                continue;
            }
        }

        LOG_FAIL("No suitable int field found on StringBuilder from candidates");
    } catch (i2c::trace_exception const& e) {
        LOG_FAIL("StringBuilder test failed: {}", e.what());
    }
}

// Property getter/setter tests
TEST(property_get_set) {
    LOG_OK("Starting property get/set tests");

    try {
        // Test System.Text.StringBuilder.Length getter/setter
        auto sb = i2c::new_ctor({"System.Text", "StringBuilder"});

        auto len_res = i2c::get_property<i2c::result<int>>(sb, "Length");
        LOG_OK("StringBuilder.Length result -> {}", len_res);

        auto len = i2c::get_property<int>(sb, "Length");
        LOG_OK("StringBuilder.Length initial -> {}", len);

        i2c::set_property(sb, "Length", 5);
        LOG_OK("Called set_Length(5) on StringBuilder");
        auto new_len = i2c::get_property<int>(sb, "Length");
        LOG_OK("StringBuilder.Length after set -> {}", new_len);

        auto set_res = i2c::set_property<i2c::result<>>(sb, "Length", 5);
        if (!set_res) {
            LOG_FAIL("Error calling set_Length(10) on StringBuilder with result! {}", set_res.error());
        } else {
            LOG_OK("Called set_Length(10) on StringBuilder");
            auto new_len_res = i2c::get_property<i2c::result<int>>(sb, "Length");
            LOG_OK("StringBuilder.Length after set -> {}", new_len_res);
        }
    } catch (i2c::trace_exception const& e) {
        LOG_FAIL("StringBuilder property tests failed: {}", e.what());
    }

    // Test List<int>.Count getter after Add
    try {
        auto list_klass = i2c::find_class({"System.Collections.Generic", "List`1"});
        auto int_klass = i2c::find_class({"System", "Int32"});

        auto* generic_list_klass = i2c::value_or_throw(i2c::make_generic(list_klass, {int_klass}));
        auto list_instance = i2c::new_ctor(generic_list_klass);

        i2c::run_method<void>(list_instance, "Add", 10);
        LOG_OK("Called List<int>.Add(10)");
        auto cnt = i2c::get_property<int>(list_instance, "Count");
        LOG_OK("List<int>.Count -> {}", cnt);
    } catch (i2c::trace_exception const& e) {
        LOG_FAIL("List<int> property test failed: {}", e.what());
    }
}

// Missing field tests
TEST(missing_field) {
    LOG_OK("Starting missing field test");

    try {
        auto obj = i2c::new_ctor({"System", "Object"});

        auto get_res = i2c::get_field<i2c::result<int>>(obj, "NotReal");
        if (get_res) {
            LOG_FAIL("Getting field 'NotReal' somehow succeded! {}", get_res.value());
        } else {
            LOG_OK("Getting field 'NotReal' failed safely: {}", get_res.error());
        }

        auto set_res = i2c::set_field<i2c::result<>>(obj, "NotReal", 100);
        if (set_res) {
            LOG_FAIL("Setting field 'NotReal' somehow succeded!");
        } else {
            LOG_OK("Setting field 'NotReal' failed safely: {}", set_res.error());
        }
    } catch (i2c::trace_exception const& e) {
        LOG_FAIL("Missing field test failed: {}", e.what());
    }
}

// Missing property tests
TEST(missing_property) {
    LOG_OK("Starting missing property test");

    try {
        auto obj = i2c::new_ctor({"System", "Object"});

        auto get_res = i2c::get_property<i2c::result<int>>(obj, "NotReal");
        if (get_res) {
            LOG_FAIL("Getting property 'NotReal' somehow succeded! {}", get_res.value());
        } else {
            LOG_OK("Getting property 'NotReal' failed safely: {}", get_res.error());
        }

        auto set_res = i2c::set_property<i2c::result<>>(obj, "NotReal", 100);
        if (set_res) {
            LOG_FAIL("Setting property 'NotReal' somehow succeded!");
        } else {
            LOG_OK("Setting property 'NotReal' failed safely: {}", set_res.error());
        }
    } catch (i2c::trace_exception const& e) {
        LOG_FAIL("Missing property test failed: {}", e.what());
    }
}

// Missing method test
TEST(missing_method) {
    LOG_OK("Starting missing method test");

    try {
        auto obj = i2c::new_ctor({"System", "Object"});

        auto res = i2c::run_method<i2c::result<int>>(obj, "NotReal");
        if (res) {
            LOG_FAIL("Running method 'NotReal' somehow succeded! {}", res.value());
        } else {
            LOG_OK("Running method 'NotReal' failed safely: {}", res.error());
        }
    } catch (i2c::trace_exception const& e) {
        LOG_FAIL("Missing method test failed: {}", e.what());
    }
}

TEST(boxed_value_type_invoke_and_fields) {
    struct IncompleteForwardType;
    static_assert(!i2c::detail::boxed_object_ptr<IncompleteForwardType*>);
    static_assert(!i2c::detail::boxed_object_ptr<void*>);
    static_assert(!i2c::detail::boxed_object_ptr<int*>);
    static_assert(i2c::detail::boxed_object_ptr<Il2CppObject*>);

    LOG_OK("Starting boxed value type invoke and field tests");
    i2c::functions::initialize();

    try {
        // 1. Boxed primitive receiver on value-type instance method (Int64.ToString)
        int64_t raw_i64 = -9000000000000LL;
        Il2CppObject* boxed_i64 = i2c::functions::value_box(i2c::class_of<int64_t>(), &raw_i64);
        auto i64_str = i2c::run_method<StringW>(boxed_i64, "ToString");
        if (static_cast<std::string>(i64_str) == "-9000000000000") {
            LOG_OK("Boxed Int64.ToString() -> {}", static_cast<std::string>(i64_str));
        } else {
            LOG_FAIL("Boxed Int64.ToString() mismatch: got '{}', expected '-9000000000000'", static_cast<std::string>(i64_str));
        }

        // 2. Boxed struct receiver on value-type property getter (Vector3.magnitude)
        ValueW<12, "UnityEngine", "Vector3"> vec{};
        float comps[3] = {3.0f, 4.0f, 0.0f};
        std::memcpy(vec.instance.data(), comps, sizeof(comps));
        Il2CppObject* boxed_vec = i2c::functions::value_box(i2c::class_of<decltype(vec)>(), vec.convert());
        auto mag = i2c::get_property<float>(boxed_vec, "magnitude");
        if (std::fabs(mag - 5.0f) < 1e-4f) {
            LOG_OK("Boxed Vector3.magnitude -> {}", mag);
        } else {
            LOG_FAIL("Boxed Vector3.magnitude mismatch: got {}, expected 5.0", mag);
        }

        // 3. Boxed value-type receiver on reference-type declaring class (Object.GetType & Enum.ToString)
        // Must NOT be unboxed because System.Object and System.Enum are reference types.
        auto sys_type = i2c::run_method<Il2CppReflectionType*>(boxed_i64, "GetType");
        if (sys_type && i2c::functions::class_from_system_type(sys_type) == i2c::class_of<int64_t>()) {
            LOG_OK("Boxed Int64.GetType() resolved System.Int64");
        } else {
            LOG_FAIL("Boxed Int64.GetType() failed or returned wrong type");
        }

        auto dow_klass = i2c::find_class({"System", "DayOfWeek"});
        int32_t wed = 3;
        Il2CppObject* boxed_enum = i2c::functions::value_box(dow_klass, &wed);
        auto enum_str = i2c::run_method<StringW>(boxed_enum, "ToString");
        if (static_cast<std::string>(enum_str) == "Wednesday") {
            LOG_OK("Boxed DayOfWeek.ToString() -> {}", static_cast<std::string>(enum_str));
        } else {
            LOG_FAIL("Boxed DayOfWeek.ToString() mismatch: got '{}', expected 'Wednesday'", static_cast<std::string>(enum_str));
        }

        // 4. Boxed value-type passed as value-type argument (Math.Abs(int) & Int32.CompareTo(int))
        int32_t neg = -12345;
        Il2CppObject* boxed_neg = i2c::functions::value_box(i2c::class_of<int32_t>(), &neg);
        auto abs_val = i2c::run_method<int32_t>({"System", "Math"}, "Abs", boxed_neg);
        if (abs_val == 12345) {
            LOG_OK("Math.Abs(boxed -12345) -> {}", abs_val);
        } else {
            LOG_FAIL("Math.Abs(boxed -12345) mismatch: got {}, expected 12345", abs_val);
        }

        int32_t a = 10;
        int32_t b = 10;
        Il2CppObject* boxed_a = i2c::functions::value_box(i2c::class_of<int32_t>(), &a);
        Il2CppObject* boxed_b = i2c::functions::value_box(i2c::class_of<int32_t>(), &b);
        auto cmp = i2c::run_method<int32_t>(boxed_a, "CompareTo", boxed_b);
        if (cmp == 0) {
            LOG_OK("Boxed Int32(10).CompareTo(boxed Int32(10)) -> 0");
        } else {
            LOG_FAIL("Boxed Int32.CompareTo mismatch: got {}, expected 0", cmp);
        }

        // 5. Boxed value-type passed to System.Object parameter must remain boxed (Int32.Equals(object))
        auto eq_obj_method = i2c::find_method(i2c::class_of<int32_t>(), {"Equals", {}, {i2c::type_of<Il2CppObject*>()}});
        auto eq_res = i2c::run_method<bool>(boxed_a, eq_obj_method, boxed_b);
        if (eq_res) {
            LOG_OK("Boxed Int32(10).Equals(object boxed 10) -> true");
        } else {
            LOG_FAIL("Boxed Int32(10).Equals(object boxed 10) returned false");
        }

        // 6. Boxed value-type passed to set_field on an int field
        auto sb = i2c::new_ctor({"System.Text", "StringBuilder"});
        int32_t target_len = 7;
        Il2CppObject* boxed_len = i2c::functions::value_box(i2c::class_of<int32_t>(), &target_len);
        i2c::set_property(sb, "Length", boxed_len);
        auto actual_len = i2c::get_property<int32_t>(sb, "Length");
        if (actual_len == 7) {
            LOG_OK("StringBuilder.Length set via boxed int -> {}", actual_len);
        } else {
            LOG_FAIL("StringBuilder.Length set via boxed int mismatch: got {}, expected 7", actual_len);
        }

        char const* field_candidates[] = {"m_MaxCapacity", "m_ChunkLength", "m_capacity", "m_ChunkOffset"};
        bool tested_field = false;
        for (auto const& f_name : field_candidates) {
            auto orig = i2c::get_field<i2c::result<int32_t>>(sb, f_name);
            if (!orig) {
                continue;
            }
            int32_t next_val = orig.value() > 0 ? orig.value() - 1 : orig.value() + 1;
            Il2CppObject* boxed_next = i2c::functions::value_box(i2c::class_of<int32_t>(), &next_val);
            i2c::set_field(sb, f_name, boxed_next);
            auto readback = i2c::get_field<int32_t>(sb, f_name);
            if (readback == next_val) {
                LOG_OK("set_field '{}' via boxed int -> {}", f_name, readback);
            } else {
                LOG_FAIL("set_field '{}' via boxed int mismatch: got {}, expected {}", f_name, readback, next_val);
            }
            tested_field = true;
            break;
        }
        if (!tested_field) {
            LOG_FAIL("No suitable int field found on StringBuilder for boxed set_field test");
        }
    } catch (i2c::trace_exception const& e) {
        LOG_FAIL("Boxed value type test failed: {}", e.what());
    }
}
