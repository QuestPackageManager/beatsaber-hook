#include "api.hpp"

#include "tests.hpp"

#include <atomic>
#include <thread>
#include <vector>

// Ensure concurrent CheckS_GlobalMetadata calls initialize global metadata safely without data races or invalid decoded records.
TEST(global_metadata_concurrent_init) {
    using namespace i2c::functions;
    initialize();

    auto* list = class_from_name(get_corlib(), "System.Collections.Generic", "List`1");
    if (!list || !list->typeMetadataHandle) {
        LOG_FAIL("System.Collections.Generic.List`1 has no metadata handle");
        return;
    }

    constexpr int thread_count = 4;
    std::atomic<int> ready{0};
    std::atomic<bool> start{false};
    std::atomic<bool> failed{false};

    std::vector<std::thread> workers;
    workers.reserve(thread_count);
    for (int i = 0; i < thread_count; ++i) {
        workers.emplace_back([&]() {
            ready.fetch_add(1, std::memory_order_acq_rel);
            while (!start.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            CheckS_GlobalMetadata();
            auto index = MetadataCache_GetIndexForTypeDefinition(list);
            auto const* def = MetadataCache_GetTypeDefinitionFromIndex(index);
            auto const* container = def ? MetadataCache_GetGenericContainerFromIndex(def->genericContainerIndex) : nullptr;
            auto const* param = container ? MetadataCache_GetGenericParameterFromIndex(container->genericParameterStart) : nullptr;
            if (!def || !container || !param || std::string_view(MetadataCache_GetStringFromIndex(def->nameIndex)) != "List`1" ||
                std::string_view(MetadataCache_GetStringFromIndex(param->nameIndex)) != "T") {
                failed.store(true, std::memory_order_release);
            }
        });
    }

    while (ready.load(std::memory_order_acquire) < thread_count) {
        std::this_thread::yield();
    }
    start.store(true, std::memory_order_release);
    for (auto& worker : workers) {
        worker.join();
    }

    if (failed.load(std::memory_order_acquire)) {
        LOG_FAIL("Concurrent global metadata initialization produced invalid decoded records");
    } else {
        LOG_OK("Concurrent global metadata initialization succeeded across {} threads", thread_count);
    }
}

TEST(global_metadata_resolution) {
    using namespace i2c::functions;
    initialize();
    CheckS_GlobalMetadata();

    if (!s_GlobalMetadata || !s_GlobalMetadataHeader || !s_Il2CppMetadataRegistration) {
        LOG_FAIL("Global metadata roots contain a null pointer");
        return;
    }
    if (static_cast<uint32_t>(s_GlobalMetadataHeader->sanity) != 0xFAB11BAF) {
        LOG_FAIL("Resolved global metadata header has invalid sanity value");
        return;
    }
    if (s_Il2CppMetadataRegistration->typesCount <= 0 || !s_Il2CppMetadataRegistration->types ||
        s_Il2CppMetadataRegistration->typeDefinitionsSizesCount <= 0 || !s_Il2CppMetadataRegistration->typeDefinitionsSizes) {
        LOG_FAIL("Resolved metadata registration has no type or type-size table");
        return;
    }
    LOG_OK(
        "Global metadata roots resolved (metadata version {}, {} registered types)",
        s_GlobalMetadataHeader->version,
        s_Il2CppMetadataRegistration->typesCount
    );
}

TEST(global_metadata_type_definition_lookup) {
    using namespace i2c::functions;
    initialize();
    CheckS_GlobalMetadata();

    if (!GlobalMetadata_GetTypeInfoFromTypeDefinitionIndex || !s_Il2CppMetadataRegistration ||
        s_Il2CppMetadataRegistration->typeDefinitionsSizesCount <= 0) {
        LOG_FAIL("Type-definition lookup or its metadata registration is unavailable");
        return;
    }

    // Type::GetClass accepts an Il2CppType*, whereas the function being resolved accepts an index.
    // Exercise both ends of the table and the invalid-index sentinel with either Unity 6 resolver.
    for (TypeDefinitionIndex index : {0, s_Il2CppMetadataRegistration->typeDefinitionsSizesCount - 1}) {
        auto* klass = GlobalMetadata_GetTypeInfoFromTypeDefinitionIndex(index);
        if (!klass || type_get_class(const_cast<Il2CppType*>(class_get_type_const(klass))) != klass) {
            LOG_FAIL("Type-definition index {} did not round-trip through Type::GetClass", index);
        } else {
            LOG_OK("Type-definition index {} round-tripped through Type::GetClass", index);
        }
    }
    if (GlobalMetadata_GetTypeInfoFromTypeDefinitionIndex(kTypeDefinitionIndexInvalid) != nullptr) {
        LOG_FAIL("Invalid type-definition index did not return null");
    } else {
        LOG_OK("Invalid type-definition index returned null");
    }
}

// Metadata v39 records are decoded copies, while Unity's handles point at the packed rows
TEST(metadata_record_accessors) {
    using namespace i2c::functions;
    initialize();

    auto* list = class_from_name(get_corlib(), "System.Collections.Generic", "List`1");
    auto index = MetadataCache_GetIndexForTypeDefinition(list);
    auto* definition = MetadataCache_GetTypeDefinitionFromIndex(index);
    if (std::string_view(MetadataCache_GetStringFromIndex(definition->nameIndex)) != "List`1" ||
        MetadataCache_GetTypeHandleFromIndex(index) != list->typeMetadataHandle || MetadataCache_GetIndexForTypeDefinition(definition) != index) {
        LOG_FAIL("List`1 type definition {} did not round-trip", index);
    } else {
        LOG_OK("List`1 type definition {} round-tripped", index);
    }

    auto* container = MetadataCache_GetGenericContainerFromIndex(definition->genericContainerIndex);
    auto* parameter = MetadataCache_GetGenericParameterFromIndex(container->genericParameterStart);
    auto* add_parameter = method_get_param(class_get_method_from_name(list, "Add", 1), 0);
    if (std::string_view(MetadataCache_GetStringFromIndex(parameter->nameIndex)) != "T" ||
        MetadataCache_GetGenericParameterIndexFromParameter(add_parameter->data.genericParameterHandle) != container->genericParameterStart) {
        LOG_FAIL("List`1 generic parameter {} did not round-trip", container->genericParameterStart);
    } else {
        LOG_OK("List`1 generic parameter T round-tripped");
    }

    // Ensure null metadata handles and null classes return invalid indices and null records.
    auto null_param_index = MetadataCache_GetGenericParameterIndexFromParameter(nullptr);
    if (null_param_index != kGenericParameterIndexInvalid || MetadataCache_GetGenericParameterFromIndex(null_param_index) != nullptr) {
        LOG_FAIL("Null generic parameter handle returned index {}, expected {}", null_param_index, kGenericParameterIndexInvalid);
    } else {
        LOG_OK("Null generic parameter handle returned invalid index");
    }

    auto null_type_index = MetadataCache_GetIndexForTypeDefinition(static_cast<Il2CppClass const*>(nullptr));
    if (null_type_index != kTypeDefinitionIndexInvalid || MetadataCache_GetTypeDefinition(nullptr) != nullptr) {
        LOG_FAIL("Null class returned metadata index {}, expected {}", null_type_index, kTypeDefinitionIndexInvalid);
    } else {
        LOG_OK("Null class returned invalid metadata index");
    }
}

// Ensure synthesized array classes (which have no typeMetadataHandle) return an invalid index and null definition.
TEST(array_class_metadata_lookup) {
    using namespace i2c::functions;
    initialize();

    auto* element = defaults->int32_class;
    if (!element || !element->typeMetadataHandle) {
        LOG_FAIL("System.Int32 has no metadata handle");
        return;
    }
    auto index = MetadataCache_GetIndexForTypeDefinition(element);
    if (index == kTypeDefinitionIndexInvalid || MetadataCache_GetTypeHandleFromIndex(index) != element->typeMetadataHandle) {
        LOG_FAIL("System.Int32 metadata handle did not round-trip (index {})", index);
        return;
    }
    LOG_OK("System.Int32 metadata handle round-tripped (index {})", index);

    for (unsigned rank : {1u, 2u}) {
        auto* array = array_class_get(element, rank);
        if (!array || array->typeMetadataHandle) {
            LOG_FAIL("Expected a rank-{} System.Int32 array without a metadata handle", rank);
            continue;
        }
        auto arrayIndex = MetadataCache_GetIndexForTypeDefinition(array);
        if (arrayIndex != kTypeDefinitionIndexInvalid) {
            LOG_FAIL("Rank-{} System.Int32 array returned metadata index {}, expected {}", rank, arrayIndex, kTypeDefinitionIndexInvalid);
        } else {
            LOG_OK("Rank-{} System.Int32 array has no metadata index", rank);
        }
        if (MetadataCache_GetTypeDefinition(array) != nullptr) {
            LOG_FAIL("Rank-{} System.Int32 array returned a metadata definition", rank);
        } else {
            LOG_OK("Rank-{} System.Int32 array has no metadata definition", rank);
        }
    }
}

// Verify that xref-resolved Class_GetPtrClass and GenericClass_CreateClass/GetClass produce valid runtime classes.
TEST(class_ptr_and_generic_create_xrefs) {
    using namespace i2c::functions;
    initialize();
    CheckS_GlobalMetadata();

    if (!Class_GetPtrClass || !GenericClass_CreateClass || !GenericClass_GetClass) {
        LOG_FAIL("Class_GetPtrClass or GenericClass_CreateClass/GetClass was not resolved");
        return;
    }

    auto* element = defaults->int32_class;
    if (!element) {
        LOG_FAIL("System.Int32 default class is null");
        return;
    }

    LOG_OK("Testing Class_GetPtrClass on System.Int32 ({})", fmt::ptr(Class_GetPtrClass));
    auto* ptr_class = Class_GetPtrClass(element);
    if (!ptr_class || !type_is_pointer_type(class_get_type_const(ptr_class)) || class_get_element_class(ptr_class) != element ||
        Class_GetPtrClass(element) != ptr_class) {
        LOG_FAIL("Class_GetPtrClass(System.Int32) returned invalid pointer class {}", fmt::ptr(ptr_class));
    } else {
        LOG_OK("Class_GetPtrClass(System.Int32) resolved valid pointer class {}", class_get_name_const(ptr_class));
    }

    if (!s_Il2CppMetadataRegistration || !s_Il2CppMetadataRegistration->genericClasses || s_Il2CppMetadataRegistration->genericClassesCount <= 0) {
        LOG_FAIL("Metadata registration has no generic classes table");
        return;
    }

    Il2CppGenericClass* uncached = nullptr;
    for (int32_t i = 0; i < s_Il2CppMetadataRegistration->genericClassesCount; ++i) {
        auto* candidate = s_Il2CppMetadataRegistration->genericClasses[i];
        if (candidate && candidate->type && !candidate->cached_class) {
            uncached = candidate;
            break;
        }
    }
    if (!uncached) {
        LOG_FAIL("Could not find an uncached Il2CppGenericClass to exercise GenericClass_CreateClass");
        return;
    }

    LOG_OK("Testing GenericClass_CreateClass via GenericClass_GetClass ({})", fmt::ptr(GenericClass_CreateClass));
    auto* created = GenericClass_GetClass(uncached);
    if (!created || created->klass != created || created->generic_class != uncached || uncached->cached_class != created) {
        LOG_FAIL("GenericClass_CreateClass returned invalid class {}", fmt::ptr(created));
    } else {
        LOG_OK("GenericClass_CreateClass materialized {} ({})", class_get_name_const(created), fmt::ptr(created));
    }
}

// Assembly enumeration and presence checks
TEST(assembly_enumeration) {
    LOG_OK("Starting assembly enumeration test");

    i2c::functions::initialize();
    auto* domain = i2c::functions::domain_get();
    if (!domain) {
        LOG_FAIL("il2cpp domain_get returned null");
        return;
    }

    size_t asm_count = 0;
    auto** assemblies = i2c::functions::domain_get_assemblies(domain, &asm_count);
    if (!assemblies) {
        LOG_FAIL("domain_get_assemblies returned null");
        return;
    }

    LOG_OK("Found {} assemblies", asm_count);
    std::vector<std::string> names;
    names.reserve(asm_count);
    auto* corlib = i2c::functions::get_corlib();
    bool found_corlib = false;
    for (size_t i = 0; i < asm_count; ++i) {
        auto* asm_ptr = assemblies[i];
        if (!asm_ptr) {
            LOG_FAIL("Assembly[{}] was null", i);
            continue;
        }
        auto* img = i2c::functions::assembly_get_image(asm_ptr);
        char const* a_name = img ? img->name : nullptr;
        if (a_name) {
            names.emplace_back(a_name);
            LOG_OK("Assembly[{}] -> {}", i, a_name);
            if (i2c::functions::domain_assembly_open(domain, a_name) != asm_ptr) {
                LOG_FAIL("Assembly[{}] did not round-trip by its image name: {}", i, a_name);
            }
            found_corlib |= img == corlib;
        } else {
            LOG_FAIL("Assembly[{}] had null image/name", i);
        }
    }

    // Assembly names vary by game and may include .dll. Check the runtime's actual corlib
    // and lookup results instead of assuming Assembly-CSharp or firstpass exists.
    if (!corlib || !found_corlib) {
        LOG_FAIL("The runtime's corlib image was missing from assembly enumeration");
    } else {
        LOG_OK("Assembly enumeration includes the runtime's corlib image");
    }
    if (i2c::functions::domain_assembly_open(domain, "BSHook.Nonexistent.Assembly.For.Tests.dll")) {
        LOG_FAIL("Assembly lookup unexpectedly resolved a nonexistent assembly");
    } else {
        LOG_OK("Assembly lookup returned null for a nonexistent assembly");
    }

    // Ensure we found at least one assembly (sanity)
    if (names.empty()) {
        LOG_FAIL("No assembly names were discovered (unexpected)");
    } else {
        LOG_OK("Assembly enumeration completed successfully ({} entries)", names.size());
    }
}

// resolve_icall must never throw, even for a nonexistent icall - failures are reported through the
// returned i2c::result instead (icall resolution commonly runs during static initialization, where an
// uncaught exception would crash the whole mod at load time).
TEST(resolve_icall_never_throws) {
    constexpr char const* bogus_icall = "This::Icall::Does::Not::Exist";

    bool threw = false;
    i2c::result<function_ptr_t<void>> res(nullptr);
    try {
        res = i2c::resolve_icall<void>(bogus_icall);
    } catch (...) {
        threw = true;
    }
    if (threw) {
        LOG_FAIL("resolve_icall threw for a nonexistent icall - it must return an error result instead");
    } else if (!res.has_value()) {
        LOG_OK("resolve_icall returned an error result instead of throwing: {}", res.error());
    } else {
        LOG_FAIL("resolve_icall unexpectedly resolved a nonexistent icall");
    }

    // Sanity check that a real, long-standing icall still resolves successfully.
    constexpr char const* real_icall = "UnityEngine.Time::get_realtimeSinceStartup";
    auto real_res = i2c::resolve_icall<float>(real_icall);
    if (real_res.has_value()) {
        LOG_OK("resolve_icall resolved a real icall successfully");
    } else {
        LOG_FAIL("resolve_icall failed to resolve a real icall (may be okay if it was renamed/stripped): {}", real_res.error());
    }
}

TEST(metadata_index_bounds_checks) {
    using namespace i2c::functions;
    initialize();
    CheckS_GlobalMetadata();

    int32_t const type_count = s_GlobalMetadataHeader->typeDefinitions.count;
    int32_t const str_size = s_GlobalMetadataHeader->strings.size;
    int32_t const gc_count = static_cast<int32_t>(static_cast<size_t>(s_GlobalMetadataHeader->genericContainers.size) / sizeof(Il2CppGenericContainer));
    int32_t const gp_count = s_GlobalMetadataHeader->genericParameters.count;
    int32_t const exported_count =
        static_cast<int32_t>(static_cast<size_t>(s_GlobalMetadataHeader->exportedTypeDefinitions.size) / sizeof(TypeDefinitionIndex));
    int32_t const nested_count =
        static_cast<int32_t>(static_cast<size_t>(s_GlobalMetadataHeader->nestedTypes.size) / sizeof(TypeDefinitionIndex));

    bool ok = true;
    for (int32_t bad : {-2, kTypeDefinitionIndexInvalid, type_count, 99999999}) {
        if (MetadataCache_GetTypeDefinitionFromIndex(bad) != nullptr) {
            LOG_FAIL("MetadataCache_GetTypeDefinitionFromIndex({}) did not return null", bad);
            ok = false;
        }
        if (MetadataCache_GetTypeHandleFromIndex(bad) != nullptr) {
            LOG_FAIL("MetadataCache_GetTypeHandleFromIndex({}) did not return null", bad);
            ok = false;
        }
    }

    for (int32_t bad : {-2, -1, str_size, 99999999}) {
        if (MetadataCache_GetStringFromIndex(bad) != nullptr) {
            LOG_FAIL("MetadataCache_GetStringFromIndex({}) did not return null", bad);
            ok = false;
        }
    }

    for (int32_t bad : {-2, kGenericContainerIndexInvalid, gc_count, 99999999}) {
        if (MetadataCache_GetGenericContainerFromIndex(bad) != nullptr) {
            LOG_FAIL("MetadataCache_GetGenericContainerFromIndex({}) did not return null", bad);
            ok = false;
        }
    }

    for (int32_t bad : {-2, kGenericParameterIndexInvalid, gp_count, 99999999}) {
        if (MetadataCache_GetGenericParameterFromIndex(bad) != nullptr) {
            LOG_FAIL("MetadataCache_GetGenericParameterFromIndex({}) did not return null", bad);
            ok = false;
        }
    }

    for (int32_t bad : {-2, kTypeDefinitionIndexInvalid, exported_count, 99999999}) {
        if (MetadataCache_GetExportedTypeFromIndex(bad) != kTypeDefinitionIndexInvalid) {
            LOG_FAIL("MetadataCache_GetExportedTypeFromIndex({}) did not return invalid index", bad);
            ok = false;
        }
    }

    for (int32_t bad : {-2, -1, nested_count, 99999999}) {
        if (MetadataCache_GetNestedTypeFromIndex(bad) != nullptr) {
            LOG_FAIL("MetadataCache_GetNestedTypeFromIndex({}) did not return null", bad);
            ok = false;
        }
    }

    Il2CppTypeDefinition dummy{};
    if (MetadataCache_GetIndexForTypeDefinition(static_cast<Il2CppTypeDefinition const*>(nullptr)) != kTypeDefinitionIndexInvalid ||
        MetadataCache_GetIndexForTypeDefinition(&dummy) != kTypeDefinitionIndexInvalid) {
        LOG_FAIL("MetadataCache_GetIndexForTypeDefinition accepted out-of-range or null pointer");
        ok = false;
    }

    if (ok) {
        LOG_OK("All metadata index bounds checks returned null/invalid safely");
    }
}
