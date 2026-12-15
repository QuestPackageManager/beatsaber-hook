cmake_minimum_required(VERSION 3.22)

# Package metadata comes from the QPM v2 manifest
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/qpm2.json" QPM_MANIFEST)
string(JSON MOD_ID GET "${QPM_MANIFEST}" id)
string(JSON MOD_VERSION GET "${QPM_MANIFEST}" version)
set(COMPILE_ID ${MOD_ID})

# Android NDK toolchain: ndkpath.txt is written by `qpm ndk resolve`
if (NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ndkpath.txt")
        file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/ndkpath.txt" ANDROID_NDK_PATH LIMIT_COUNT 1)
    elseif (DEFINED ENV{ANDROID_NDK_HOME})
        set(ANDROID_NDK_PATH "$ENV{ANDROID_NDK_HOME}")
    else()
        message(FATAL_ERROR "No Android NDK found; run 'qpm ndk resolve -d' or set ANDROID_NDK_HOME")
    endif()
    file(TO_CMAKE_PATH "${ANDROID_NDK_PATH}" ANDROID_NDK_PATH)
    set(CMAKE_TOOLCHAIN_FILE "${ANDROID_NDK_PATH}/build/cmake/android.toolchain.cmake")
endif()
set(ANDROID_PLATFORM 24)
set(ANDROID_ABI arm64-v8a)
set(ANDROID_STL c++_static)
set(ANDROID_USE_LEGACY_TOOLCHAIN_FILE OFF)

if (NOT DEFINED CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

project(${COMPILE_ID})

# Applies include paths, compile flags and link inputs from the QPM-generated toolchain.json
include(cmake/qpm-toolchain.cmake)

# C++ standard
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED 23)

# Provide compile commands so they can be used for intellisense
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Set compiler options
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE)
add_compile_options(-frtti -fexceptions -O3)
add_compile_options(-Wall -Wextra -Werror -Wno-extra-qualification -Wno-vla-cxx-extension)

# Hide beatsaber-hook's own symbols by default. Only declarations marked with
# BS_HOOKS_EXPORT (the public API) and third-party symbols we do not exclude
# (Capstone) remain visible. Mods instantiate header-only templates themselves.
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

# clangd bug https://github.com/clangd/clangd/issues/1167
add_compile_options(-Wno-pragma-pack)
# add_compile_options(-Wno-vla-cxx-extension)
# Expose package metadata
add_compile_definitions(VERSION="${MOD_VERSION}")
add_compile_definitions(MOD_ID="${MOD_ID}")

add_compile_definitions(VERSION_NUMBER=300150000)
add_compile_definitions(UNITY_6 UNITY_6_3)

# Trim source folder in logcat messages
string(LENGTH "${CMAKE_CURRENT_SOURCE_DIR}/" FOLDER_LENGTH)
add_compile_definitions(PAPER_ROOT_FOLDER_LENGTH=${FOLDER_LENGTH})

# Define the code directories
set(SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src)
set(INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include)
set(SHARED_DIR ${CMAKE_CURRENT_SOURCE_DIR}/shared)

function(shared_setup TARGET)
    # Add include directories to compilation
    target_include_directories(${TARGET} PUBLIC ${SHARED_DIR})

    # Link necessary Android libraries
    target_link_libraries(${TARGET} PRIVATE -llog)

    # Dependency headers, flags and binaries restored by QPM
    qpm_apply_toolchain(${TARGET})

    # libc++ and the compiler runtime archives are owned per-DSO: hide their symbols so mods use their
    # own libc++.
    #
    # libc++abi is the exception, and beatsaber-hook is its provider. An exception can only cross a DSO
    # boundary if the whole process shares one libc++abi: it keeps the in-flight exception, the handler
    # chain and the caught-exception stack in its own globals, and a catch matches only when both sides
    # compare the same typeinfo object. With a private libc++abi per DSO, a throw in one library is not
    # caught in another and terminates instead. libc++abi.a is therefore left unexcluded on the main
    # library, and mods resolve these symbols from libbeatsaber-hook.so. Nothing else in the process
    # provides them: libsl2.so exports only the modloader API.
    #
    # libunwind stays excluded on purpose: the unwinder copy that raised the exception drives the whole
    # unwind, so a per-DSO copy works there, while libc++abi state does not.
    #
    # Capstone is deliberately NOT excluded: shared/capstone.hpp exposes Capstone types (cs_insn,
    # csh, arm64_reg) and inline helpers that call cs_malloc/cs_disasm_iter/cs_free, and
    # beatsaber-hook's out-of-line cs::* helpers consume cs_insn*. libbeatsaber-hook.so exports its
    # Capstone copy so mods using that public API resolve those symbols from it, and must match the
    # Capstone headers/ABI it was built with.
    target_link_options(${TARGET} PRIVATE
        -Wl,--exclude-libs,libc++_static.a
        -Wl,--exclude-libs,libunwind.a
        -Wl,--exclude-libs,libclang_rt.builtins-aarch64-android.a
    )

    if ("${TARGET}" STREQUAL "${COMPILE_ID}")
        # Force the libc++abi members that make up the exception runtime, so the exported set is fixed
        # instead of depending on which members libbeatsaber-hook's own code happens to use, and so a
        # mod never has to fall back to a private libc++abi copy for a symbol that is missing here.
        set(exception_runtime_symbols
            # Throwing, catching and rethrowing, and the state behind them.
            __cxa_allocate_dependent_exception
            __cxa_allocate_exception
            __cxa_begin_catch
            __cxa_call_terminate
            __cxa_call_unexpected
            __cxa_current_exception_type
            __cxa_current_primary_exception
            __cxa_decrement_exception_refcount
            __cxa_end_catch
            __cxa_free_dependent_exception
            __cxa_free_exception
            __cxa_get_exception_ptr
            __cxa_get_globals
            __cxa_get_globals_fast
            __cxa_increment_exception_refcount
            __cxa_init_primary_exception
            __cxa_rethrow
            __cxa_rethrow_primary_exception
            __cxa_throw
            __cxa_uncaught_exception
            __cxa_uncaught_exceptions
            __gxx_personality_v0
            # Termination and pure/deleted virtual calls.
            __cxa_new_handler
            __cxa_terminate_handler
            __cxa_unexpected_handler
            __cxa_pure_virtual
            __cxa_deleted_virtual
            # Helpers that throw: from a private copy they raise an exception no other DSO can catch.
            __cxa_bad_cast
            __cxa_bad_typeid
            __cxa_throw_bad_array_new_length
            __cxa_thread_atexit
            __cxa_vec_cctor
            __cxa_vec_cleanup
            __cxa_vec_ctor
            __cxa_vec_delete
            __cxa_vec_delete2
            __cxa_vec_delete3
            __cxa_vec_dtor
            __cxa_vec_new
            __cxa_vec_new2
            __cxa_vec_new3
            # Canonical typeinfo and vtable of the base exception types, so a catch in a mod matches an
            # exception thrown here and vice versa. Mangled names: typeinfo for / vtable for std::<type>.
            _ZTISt9exception _ZTVSt9exception
            _ZTISt11logic_error _ZTVSt11logic_error
            _ZTISt12domain_error _ZTVSt12domain_error
            _ZTISt16invalid_argument _ZTVSt16invalid_argument
            _ZTISt12length_error _ZTVSt12length_error
            _ZTISt12out_of_range _ZTVSt12out_of_range
            _ZTISt11range_error _ZTVSt11range_error
            _ZTISt14overflow_error _ZTVSt14overflow_error
            _ZTISt15underflow_error _ZTVSt15underflow_error
            _ZTISt13runtime_error _ZTVSt13runtime_error
            _ZTISt9bad_alloc _ZTVSt9bad_alloc
            _ZTISt13bad_exception _ZTVSt13bad_exception
            _ZTISt20bad_array_new_length _ZTVSt20bad_array_new_length
            _ZTISt8bad_cast _ZTVSt8bad_cast
            _ZTISt10bad_typeid _ZTVSt10bad_typeid
            _ZTISt9type_info _ZTVSt9type_info
        )
        foreach(symbol IN LISTS exception_runtime_symbols)
            target_link_options(${TARGET} PRIVATE -Wl,-u,${symbol})
        endforeach()
    else()
        # Test targets behave like mods: they resolve the exception runtime from libbeatsaber-hook, so
        # their own libc++abi copy must stay out of the binary.
        target_link_options(${TARGET} PRIVATE -Wl,--exclude-libs,libc++abi.a)
    endif()

    add_custom_command(
        TARGET ${TARGET}
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "debug"
        COMMAND ${CMAKE_COMMAND} -E rename "lib${TARGET}.so" "debug/lib${TARGET}.so"
        COMMAND ${CMAKE_STRIP} -d --strip-all "debug/lib${TARGET}.so" -o "lib${TARGET}.so"
        COMMENT "Create stripped and debug libraries"
    )
endfunction()

# Non-recursively get all source files
FILE(GLOB cpp_file_list ${SOURCE_DIR}/*.cpp)
FILE(GLOB c_file_list ${SOURCE_DIR}/*.c)

# Add all source files to compilation
add_library(${COMPILE_ID} SHARED ${cpp_file_list} ${c_file_list})

# Unity's reader for packed metadata v39 records, hidden so libil2cpp's copies are not interposed
set(IL2CPP_METADATA_DESERIALIZATION ${CMAKE_CURRENT_SOURCE_DIR}/extern/includes/libil2cpp/libil2cpp/vm/MetadataDeserialization.cpp)
target_sources(${COMPILE_ID} PRIVATE ${IL2CPP_METADATA_DESERIALIZATION})
set_source_files_properties(${IL2CPP_METADATA_DESERIALIZATION} PROPERTIES COMPILE_OPTIONS "-fvisibility=hidden;-w")

shared_setup(${COMPILE_ID})

# Create test target
set(TEST_ID test-${COMPILE_ID})

# Recursively get all source files
FILE(GLOB_RECURSE cpp_test_list ${SOURCE_DIR}/tests/*.cpp)
FILE(GLOB_RECURSE c_test_list ${SOURCE_DIR}/tests/*.c)

add_library(${TEST_ID} SHARED ${cpp_test_list} ${c_test_list})

shared_setup(${TEST_ID})

add_dependencies(${TEST_ID} ${COMPILE_ID})
target_link_libraries(${TEST_ID} PRIVATE ${COMPILE_ID})
