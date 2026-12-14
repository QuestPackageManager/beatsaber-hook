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

# llvm-nm of the used NDK, used to check exported symbols after every link
set(NM_EXECUTABLE ${CMAKE_NM})
if (NOT NM_EXECUTABLE)
    get_filename_component(compiler_dir ${CMAKE_CXX_COMPILER} DIRECTORY)
    find_program(NM_EXECUTABLE NAMES llvm-nm llvm-nm.exe HINTS ${compiler_dir} NO_DEFAULT_PATH)
endif()
if (NOT NM_EXECUTABLE)
    message(FATAL_ERROR "No llvm-nm found to check exported symbols, set CMAKE_NM to llvm-nm of the NDK")
endif()

function(shared_setup TARGET)
    # Add include directories to compilation
    target_include_directories(${TARGET} PUBLIC ${SHARED_DIR})

    # Link necessary Android libraries
    target_link_libraries(${TARGET} PRIVATE -llog)

    # Dependency headers, flags and binaries restored by QPM
    qpm_apply_toolchain(${TARGET})

    # Only export beatsaber-hook's API, not the statically linked libraries it pulls in (capstone).
    # Their unnamespaced C symbols (cs_*, MCInst_*, AArch64_*, ...) would interpose with the copies
    # other mods link, in both directions.
    #
    # libc++ is deliberately NOT excluded (no -Wl,--exclude-libs,ALL): mods link this library ahead of
    # their own statically linked libc++, so the linker binds their std::__ndk1::* references to these
    # exports. Hiding them makes every mod built against an earlier release fail to load with
    # 'dlopen failed: cannot locate symbol "_ZNSt6__ndk15mutexD1Ev"', as nothing else in the process
    # exports them. cmake/abi-exports.txt lists the symbols mods bind to and is checked below.
    set(hidden_archives)
    get_target_property(linked_libraries ${TARGET} LINK_LIBRARIES)
    foreach(library IN LISTS linked_libraries)
        if(library MATCHES "\.a$" AND EXISTS "${library}")
            get_filename_component(archive_name "${library}" NAME)
            target_link_options(${TARGET} PRIVATE -Wl,--exclude-libs,${archive_name})
            list(APPEND hidden_archives "${library}")
        endif()
    endforeach()

    # Check the built library's dynamic symbols against what mods link against (cmake/abi-check.cmake)
    set(check_exports OFF)
    if ("${TARGET}" STREQUAL "${COMPILE_ID}")
        # Only the library itself has to provide the pinned libc++ symbols, the tests bind to them
        set(check_exports ON)
    endif()

    list(LENGTH hidden_archives hidden_archive_count)
    set(abi_check_args
        -DTARGET_FILE=$<TARGET_FILE:${TARGET}>
        -DNM_EXECUTABLE=${NM_EXECUTABLE}
        -DEXPORTS_FILE=${CMAKE_CURRENT_SOURCE_DIR}/cmake/abi-exports.txt
        -DCHECK_EXPORTS=${check_exports}
        -DHIDDEN_ARCHIVE_COUNT=${hidden_archive_count}
    )
    if (hidden_archive_count GREATER 0)
        math(EXPR last_archive "${hidden_archive_count} - 1")
        foreach(index RANGE 0 ${last_archive})
            list(GET hidden_archives ${index} hidden_archive)
            list(APPEND abi_check_args "-DHIDDEN_ARCHIVE_${index}=${hidden_archive}")
        endforeach()
    endif()
    add_custom_command(
        TARGET ${TARGET}
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} ${abi_check_args} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/abi-check.cmake
        VERBATIM
    )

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
