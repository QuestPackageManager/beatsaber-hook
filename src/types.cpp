#include "types.hpp"

#include "arrayw.hpp"
#include "debug.hpp"
#include "members.hpp"

struct hash_pair {
    template <typename T1, typename T2>
    size_t operator()(std::pair<T1, T2> const& p) const noexcept {
        return i2c::hash_combine(p.first, p.second);
    }
    using is_transparent = std::true_type;
};

// Allow lookup of {string_view, string_view} pair, instead of constructing strings
struct pair_eq {
    template <typename T1, typename T2>
    bool operator()(std::pair<T1, T1> const& lhs, std::pair<T2, T2> const& rhs) const {
        return std::get<0>(lhs) == std::get<0>(rhs) && std::get<1>(lhs) == std::get<1>(rhs);
    }
    using is_transparent = std::true_type;
};

static std::unordered_map<std::pair<std::string, std::string>, Il2CppClass*, hash_pair, pair_eq> names_to_classes;
static std::mutex name_hash_lock;

static Il2CppClass* find_nested(Il2CppClass* declaring, std::string_view type_name) {
    if (!declaring) {
        return nullptr;
    }
    auto nested_pos = type_name.find("/");
    bool deeper_nested = nested_pos != std::string::npos;

    auto sub_type_name = type_name.substr(0, nested_pos);

    void* myIter = nullptr;
    Il2CppClass* found = nullptr;
    while (Il2CppClass* nested = i2c::functions::class_get_nested_types(declaring, &myIter)) {
        if (sub_type_name == nested->name) {
            found = nested;
            break;
        }
    }

    if (!deeper_nested) {
        return found;
    }
    return find_nested(found, type_name.substr(nested_pos + 1));
}

Il2CppClass* i2c::get_class_from_name(std::string_view namespaze, std::string_view type_name) noexcept {
    functions::initialize();
    // Check cache
    name_hash_lock.lock();
    auto itr = names_to_classes.find(std::make_pair(namespaze, type_name));
    if (itr != names_to_classes.end()) {
        name_hash_lock.unlock();
        return itr->second;
    }
    name_hash_lock.unlock();

    auto nested_pos = type_name.find("/");
    bool nested = nested_pos != std::string::npos;
    if (nested) {
        // get the first part of the nested type_name
        auto declaring_name = std::string(type_name.substr(0, nested_pos));
        // get the first class, which is the declaring class
        auto declaring = get_class_from_name(namespaze, declaring_name);
        // recursively look through the nested classes of the declaring class until we run out of tokens ('/')
        // or we run into a problem where we don't find a class
        if (auto klass = find_nested(declaring, type_name.substr(nested_pos + 1))) {
            name_hash_lock.lock();
            std::pair<std::string, std::string> key(namespaze, type_name);
            names_to_classes.emplace(key, klass);
            name_hash_lock.unlock();
            return klass;
        }
    } else {
        auto dom = RET_DEF_UNLESS(logger, functions::domain_get());
        size_t assemb_count;
        Il2CppAssembly const** all_assemb = functions::domain_get_assemblies(dom, &assemb_count);
        // search through all assemblies
        for (size_t i = 0; i < assemb_count; i++) {
            auto assemb = all_assemb[i];
            auto img = functions::assembly_get_image(assemb);
            if (!img) {
                logger.error("Assembly with name: {} has a null image!", assemb->aname.name);
                continue;
            }
            if (auto klass = functions::class_from_name(img, namespaze.data(), type_name.data())) {
                name_hash_lock.lock();
                std::pair<std::string, std::string> key(namespaze, type_name);
                names_to_classes.emplace(key, klass);
                name_hash_lock.unlock();
                return klass;
            }
        }
    }

    logger.error("Could not find class with namepace: {} and name: {}", namespaze.data(), type_name.data());
    return nullptr;
}

Il2CppReflectionType* i2c::get_system_type(Il2CppClass const* klass) noexcept {
    functions::initialize();
    return get_system_type(functions::class_get_type_const(klass));
}
Il2CppReflectionType* i2c::get_system_type(Il2CppType const* type) noexcept {
    functions::initialize();
    return reinterpret_cast<Il2CppReflectionType*>(functions::type_get_object(type));
}

// Names a class for an error message, falling back when the pointer is null.
static std::string describe_class(Il2CppClass const* klass) noexcept {
    return klass ? i2c::class_standard_name(klass) : std::string("a null class");
}

i2c::result<Il2CppClass*> i2c::try_make_generic(Il2CppClass const* klass, i2c::view<Il2CppClass const*> args) noexcept {
    functions::initialize();
    if (!klass) {
        return std::unexpected("cannot make a generic class from a null class");
    }
    auto class_type = get_system_type(klass);
    if (!class_type) {
        return std::unexpected(fmt::format("could not get the System.Type of {}", class_standard_name(klass)));
    }

    // Call Type.MakeGenericType on it
    ArrayW<Il2CppReflectionType*> arg_types(args.size());

    for (size_t i = 0; i < args.size(); i++) {
        auto arg_type = get_system_type(args[i]);
        if (!arg_type) {
            return std::unexpected(
                fmt::format("could not get the System.Type of the generic argument {}", describe_class(args[i])));
        }
        arg_types[i] = arg_type;
    }

    auto reflection_type = run_method<result<Il2CppReflectionType*>>(i2c::dynamic(class_type), "MakeGenericType", arg_types);
    if (!reflection_type) {
        return std::unexpected(fmt::format("Type.MakeGenericType failed for {}: {}", class_standard_name(klass), reflection_type.error()));
    }
    auto ret = functions::class_from_system_type(*reflection_type);
    if (!ret) {
        return std::unexpected(fmt::format("il2cpp_class_from_system_type found no class for the instantiated type of {}", class_standard_name(klass)));
    }
    return ret;
}

static void generics_to_string(Il2CppGenericClass* gen_klass, std::ostream& os) {
    auto inst = gen_klass->context.class_inst;
    if (!inst) {
        inst = gen_klass->context.method_inst;
        if (inst) {
            i2c::logger.warn("Missing class_inst in generics_to_string! Trying method_inst?");
        }
    }
    if (inst) {
        os << "<";
        for (size_t i = 0; i < inst->type_argc; i++) {
            auto typ = inst->type_argv[i];
            if (i > 0) {
                os << ", ";
            }
            os << i2c::type_simple_name(typ);
        }
        os << ">";
    } else {
        i2c::logger.warn("context->class_inst missing for gen_class!");
    }
}

std::string i2c::class_standard_name(Il2CppClass const* klass, bool generics) noexcept {
    functions::initialize();
    std::stringstream ss;
    char const* namespaze = functions::class_get_namespace(klass);
    auto declaring = functions::class_get_declaring_type(klass);
    bool has_namespace = (namespaze && namespaze[0] != '\0');
    if (!has_namespace && declaring) {
        ss << class_standard_name(declaring) << "/";
    } else {
        ss << namespaze << "::";
    }
    ss << functions::class_get_name(klass);

    if (generics) {
        functions::class_is_generic(klass);
        auto gen_class = klass->generic_class;
        if (gen_class) {
            generics_to_string(gen_class, ss);
        }
    }
    return ss.str();
}

static std::unordered_map<Il2CppClass*, char const*> type_names;
static std::mutex type_names_lock;

char const* i2c::type_simple_name(Il2CppType const* type) noexcept {
    functions::initialize();

    type_names_lock.lock();
    if (type_names.empty()) {
        auto defaults = functions::defaults;
        type_names[defaults->boolean_class] = "bool";
        type_names[defaults->byte_class] = "byte";
        type_names[defaults->sbyte_class] = "sbyte";
        type_names[defaults->char_class] = "char";
        type_names[defaults->single_class] = "float";
        type_names[defaults->double_class] = "double";
        type_names[defaults->int16_class] = "short";
        type_names[defaults->uint16_class] = "ushort";
        type_names[defaults->int32_class] = "int";
        type_names[defaults->uint32_class] = "uint";
        type_names[defaults->int64_class] = "long";
        type_names[defaults->uint64_class] = "ulong";
        type_names[defaults->object_class] = "object";
        type_names[defaults->string_class] = "string";
        type_names[defaults->void_class] = "void";
    }

    auto p = type_names.find(functions::class_from_il2cpp_type(type));
    if (p != type_names.end()) {
        char const* name = p->second;
        type_names_lock.unlock();
        return name;
    } else {
        type_names_lock.unlock();
        return functions::type_get_name(type);
    }
}

bool i2c::is_convertible_from(Il2CppType const* to, Il2CppType const* from, bool args) noexcept {
    RET_DEF_UNLESS(logger, to);
    RET_DEF_UNLESS(logger, from);
    if (args && to->byref && !from->byref) {
        return false;
    }
    functions::initialize();
    auto class_to = functions::class_from_il2cpp_type(to);
    auto class_from = functions::class_from_il2cpp_type(from);
    bool ret = (to->type == IL2CPP_TYPE_MVAR) || functions::class_is_assignable_from(class_to, class_from);
    if (!ret && functions::class_is_enum(class_to)) {
        ret = is_convertible_from(functions::class_enum_basetype(class_to), from, args);
    }
    return ret;
}

static Il2CppGenericContainer const* get_generic_container(MethodInfo const* method) {
    if (!method->is_generic) {
        SAFE_ABORT("Method is not generic!");
    }

    if (method->is_inflated) {
        auto gen_info = method->genericMethod;
#if defined(UNITY_2021) || defined(UNITY_6)
        return reinterpret_cast<Il2CppGenericContainer const*>(gen_info->methodDefinition->genericContainerHandle);
#else
        return gen_info->methodDefinition->genericContainerHandle;
#endif
    } else {
#if defined(UNITY_2021) || defined(UNITY_6)
        return reinterpret_cast<Il2CppGenericContainer const*>(method->genericContainerHandle);
#else
        return = method->genericContainer;
#endif
    }
}

// Recursively resolves method-level generic parameters (IL2CPP_TYPE_MVAR) and compound array/pointer types
// wrapping them (T[], T[,], T*) to their concrete Il2CppClass using the supplied generic type arguments.
// Returns nullptr if param_type does not depend on a method generic parameter or cannot be resolved.
static Il2CppClass const* resolve_method_generic_class(
    Il2CppType const* param_type,
    Il2CppGenericContainer const* container,
    i2c::view<Il2CppClass const*> gen_types,
    size_t param_idx
) {
    if (!param_type || !container || gen_types.empty()) {
        return nullptr;
    }
    switch (param_type->type) {
        case IL2CPP_TYPE_MVAR: {
            auto gen_idx = i2c::functions::MetadataCache_GetGenericParameterIndexFromParameter(param_type->data.genericParameterHandle) -
                           container->genericParameterStart;
            if (gen_idx < 0) {
                i2c::logger.warn("Extracted invalid gen_idx {} from parameter {}", gen_idx, param_idx);
                return nullptr;
            }
            if (static_cast<size_t>(gen_idx) >= gen_types.size()) {
                i2c::logger.warn(
                    "ParameterMatch was not supplied enough gen_types to determine type of parameter {} "
                    "(had {}, needed {})!",
                    param_idx,
                    gen_types.size(),
                    gen_idx
                );
                return nullptr;
            }
            return gen_types[gen_idx];
        }
        case IL2CPP_TYPE_SZARRAY: {
            if (auto elem_klass = resolve_method_generic_class(param_type->data.type, container, gen_types, param_idx)) {
                return i2c::functions::array_class_get(const_cast<Il2CppClass*>(elem_klass), 1);
            }
            return nullptr;
        }
        case IL2CPP_TYPE_ARRAY: {
            if (param_type->data.array) {
                if (auto elem_klass = resolve_method_generic_class(param_type->data.array->etype, container, gen_types, param_idx)) {
                    return i2c::functions::array_class_get(const_cast<Il2CppClass*>(elem_klass), param_type->data.array->rank);
                }
            }
            return nullptr;
        }
        case IL2CPP_TYPE_PTR: {
            if (auto elem_klass = resolve_method_generic_class(param_type->data.type, container, gen_types, param_idx)) {
                return i2c::functions::Class_GetPtrClass(const_cast<Il2CppClass*>(elem_klass));
            }
            return nullptr;
        }
        default:
            return nullptr;
    }
}

i2c::match i2c::param_match(MethodInfo const* method, i2c::view<Il2CppClass const*> gen_types, i2c::view<Il2CppType const*> arg_types) noexcept {
    if (method->parameters_count != arg_types.size()) {
        // logger.warn("Potential method match had wrong number of parameters {} (expected {})", method->parameters_count, arg_types.size());
        return match::none;
    }

    Il2CppGenericContainer const* container = nullptr;
    int32_t gen_count = 0;
    if (method->is_generic) {
        container = get_generic_container(method);
        gen_count = container->type_argc;
    }

    if ((size_t) gen_count != gen_types.size()) {
        // logger.warn("Potential method match had wrong number of generics {} (expected {})", gen_count, gen_types.size());
        // logger.warn("is generic {} is inflated {}", method->is_generic, method->is_inflated);
        return match::none;
    }
    // Reject null generic type arguments up front: a generic method cannot be instantiated with a null type
    // argument (e.g. a failed class lookup), and letting nullptr through would either crash when resolving
    // compound types (T[] / T*) or leave param_type as an unresolved MVAR that is_convertible_from accepts.
    for (auto const* gen : gen_types) {
        if (!gen) {
            return match::none;
        }
    }
    functions::initialize();
    bool identical = true;
    // TODO: supply boolStrictMatch and use type_equals instead of is_convertible_from if supplied?
    for (decltype(method->parameters_count) i = 0; i < method->parameters_count; i++) {
        auto param_type = method->parameters[i];
        if (arg_types[i] == nullptr) {
            logger.warn("Arg type {} is null. Method: {}", i, fmt::ptr(method));
            log_method(logger, method);
            continue;
        }
        // Defensive guard for malformed or partially inflated metadata where a method reports no generic
        // parameters (gen_count == 0) despite having an IL2CPP_TYPE_MVAR parameter.
        if (gen_count == 0 && param_type->type == IL2CPP_TYPE_MVAR) {
            logger.warn("Method has no generic parameters available to resolve MVAR parameter {}", i);
            continue;
        }
        if (auto resolved_klass = resolve_method_generic_class(param_type, container, gen_types, i)) {
            param_type = (param_type->byref) ? &resolved_klass->this_arg : &resolved_klass->byval_arg;
        }
        // parameters are identical if every param matches exactly!
        identical &= functions::type_equals(param_type, arg_types[i]);

        // TODO: just because two parameter lists match doesn't necessarily mean this is the best match...
        if (!is_convertible_from(param_type, arg_types[i], true)) {
            return match::none;
        }
    }
    return identical ? match::exact : match::convertible;
}

i2c::result<MethodInfo const*> i2c::try_make_generic(MethodInfo const* method, i2c::view<Il2CppClass const*> types) noexcept {
    // Ensure it exists and is generic
    if (!method) {
        return std::unexpected("cannot make a generic method from a null MethodInfo");
    }
    if (!method->is_generic) {
        return std::unexpected(fmt::format("cannot make a generic method from the non-generic MethodInfo {}", fmt::ptr(method)));
    }
    // Create the Il2CppReflectionMethod* from the MethodInfo* using the MethodInfo's type
    functions::initialize();
    auto method_object = functions::method_get_object(method, nullptr);
    if (!method_object) {
        return std::unexpected(fmt::format("could not get the ReflectionMethod of the MethodInfo {}", fmt::ptr(method)));
    }
    // Populate generic parameters into array
    ArrayW<Il2CppReflectionType*> types_array(types.size());
    int i = 0;
    for (auto klass : types) {
        types_array[i] = get_system_type(klass);
        if (!types_array[i]) {
            return std::unexpected(
                fmt::format("could not get the System.Type of the generic argument {}", describe_class(klass)));
        }
        i++;
    }
    // Call instance function on method object to MakeGeneric
    auto inflated_object = run_method<result<Il2CppReflectionMethod*>>(i2c::dynamic(method_object), "MakeGenericMethod", types_array);
    if (!inflated_object) {
        return std::unexpected(fmt::format("MethodBase.MakeGenericMethod failed for {}: {}", fmt::ptr(method), inflated_object.error()));
    }
    // Get MethodInfo* back from generic instantiated method
    auto inflated = functions::method_get_from_reflection(*inflated_object);
    if (!inflated) {
        return std::unexpected(
            fmt::format("the inflated method {} of {} gave no MethodInfo*", fmt::ptr(*inflated_object), fmt::ptr(method)));
    }
    // Return method to be invoked by caller
    return inflated;
}

i2c::result<Il2CppObject*> i2c::try_create_manual(Il2CppClass const* klass) noexcept {
    if (!klass) {
        return std::unexpected("cannot create an instance of a null class");
    }
    if (!klass->initialized) {
        return std::unexpected(fmt::format("cannot create an instance of the uninitialized class {}", class_standard_name(klass)));
    }
    auto obj = reinterpret_cast<Il2CppObject*>(gc_alloc_specific(klass->instance_size));
    if (!obj) {
        return std::unexpected(fmt::format("the garbage collector refused a {} byte instance of {}", klass->instance_size, class_standard_name(klass)));
    }
    obj->klass = const_cast<Il2CppClass*>(klass);
    // Call cctor, we don't bother making a new thread for the type initializer. BE WARNED!
    if (klass->has_cctor && !klass->cctor_finished_or_no_cctor && !klass->cctor_started) {
        obj->klass->cctor_started = true;
        auto cctor = run_method<result<>>(obj->klass, ".cctor");
        obj->klass->cctor_finished_or_no_cctor = true;
        if (!cctor) {
            // The instance stays allocated: a type initializer that failed partway may have published references to
            // it, so releasing the block here would leave the GC holding a pointer to freed memory.
            return std::unexpected(fmt::format("the class initializer of {} failed: {}", class_standard_name(klass), cctor.error()));
        }
    }
    return obj;
}
