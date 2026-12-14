# Checks the dynamic symbol table of a built shared library, run as a POST_BUILD step from
# CMakeLists.txt (see shared_setup). Two things are verified, both of which mods depend on:
#
#   1. Every symbol of cmake/abi-exports.txt is still exported. Mods bind their std::__ndk1::*
#      references to libbeatsaber-hook's libc++ exports, so a symbol that stops being exported breaks
#      every already-built mod at dlopen time, which no build error would otherwise hint at.
#   2. No symbol of a statically linked archive (capstone) is exported. Those are unnamespaced C names
#      that would interpose on the copies inside other mods, and let other mods' copies interpose on
#      ours, so they must stay local to this library.
#
# Inputs, all passed on the command line:
#   TARGET_FILE     shared library to inspect
#   NM_EXECUTABLE   llvm-nm (anything understanding --dynamic and --format=just-symbols)
#   EXPORTS_FILE    symbol list to require, only used when CHECK_EXPORTS is true
#   CHECK_EXPORTS   whether TARGET_FILE has to provide the pinned exports itself
#   HIDDEN_ARCHIVE_i, i = 0..HIDDEN_ARCHIVE_COUNT-1
#                   archives whose symbols must not show up in the dynamic symbol table
#
# Can also be run by hand:
#   cmake -DTARGET_FILE=build/libbeatsaber-hook.so -DNM_EXECUTABLE=llvm-nm \
#         -DEXPORTS_FILE=cmake/abi-exports.txt -DCHECK_EXPORTS=ON -P cmake/abi-check.cmake

# A -P script has no cmake_minimum_required, so policies start at OLD: IN_LIST would not be an
# operator in if(), and quoted arguments would still be dereferenced as variables
cmake_policy(SET CMP0057 NEW)
cmake_policy(SET CMP0054 NEW)

if (NOT NM_EXECUTABLE)
    message(FATAL_ERROR "abi-check: NM_EXECUTABLE is not set, set it to llvm-nm of the NDK")
endif()

if (NOT TARGET_FILE OR NOT EXISTS "${TARGET_FILE}")
    message(FATAL_ERROR "abi-check: TARGET_FILE '${TARGET_FILE}' does not exist")
endif()

# Lists the symbols a file defines: the dynamic ones for a shared library, the global ones for an
# archive
function(list_defined_symbols output file mode)
    if(mode STREQUAL "archive")
        set(nm_args "--extern-only")
    else()
        set(nm_args "--dynamic")
    endif()
    execute_process(
        COMMAND "${NM_EXECUTABLE}" ${nm_args} "--defined-only" "--format=just-symbols" "${file}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE symbols
        ERROR_VARIABLE error
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "abi-check: ${NM_EXECUTABLE} failed on ${file}: ${error}")
    endif()
    # Archives get a "member.c.o:" line per object, which is not a symbol
    string(REPLACE "\n" ";" symbols "${symbols}")
    set(filtered)
    foreach(symbol IN LISTS symbols)
        string(STRIP "${symbol}" symbol)
        if(NOT symbol STREQUAL "" AND NOT symbol MATCHES "\\.(c|cc|cpp)\\.o:$")
            list(APPEND filtered "${symbol}")
        endif()
    endforeach()
    set("${output}" "${filtered}" PARENT_SCOPE)
endfunction()

list_defined_symbols(exported_symbols "${TARGET_FILE}" "library")

set(missing_exports)
if (CHECK_EXPORTS)
    if (NOT EXPORTS_FILE OR NOT EXISTS "${EXPORTS_FILE}")
        message(FATAL_ERROR "abi-check: EXPORTS_FILE '${EXPORTS_FILE}' does not exist")
    endif()
    file(STRINGS "${EXPORTS_FILE}" pinned_symbols ENCODING UTF-8)
    foreach(symbol IN LISTS pinned_symbols)
        string(STRIP "${symbol}" symbol)
        if(symbol STREQUAL "" OR symbol MATCHES "^#")
            continue()
        endif()
        if(NOT symbol IN_LIST exported_symbols)
            list(APPEND missing_exports "${symbol}")
        endif()
    endforeach()
endif()

set(leaked_symbols)
if (DEFINED HIDDEN_ARCHIVE_COUNT AND HIDDEN_ARCHIVE_COUNT GREATER 0)
    math(EXPR last_archive "${HIDDEN_ARCHIVE_COUNT} - 1")
    foreach(index RANGE 0 ${last_archive})
        set(archive "${HIDDEN_ARCHIVE_${index}}")
        if(NOT EXISTS "${archive}")
            message(FATAL_ERROR "abi-check: hidden archive '${archive}' does not exist")
        endif()
        list_defined_symbols(archive_symbols "${archive}" "archive")
        get_filename_component(archive_name "${archive}" NAME)
        foreach(symbol IN LISTS archive_symbols)
            if(symbol IN_LIST exported_symbols)
                list(APPEND leaked_symbols "${archive_name}: ${symbol}")
            endif()
        endforeach()
    endforeach()
endif()

if(missing_exports)
    list(LENGTH missing_exports missing_count)
    string(REPLACE ";" "\n  " missing_list "${missing_exports}")
    message(FATAL_ERROR
        "${TARGET_FILE} no longer exports ${missing_count} symbol(s) that already-built mods bind to:\n"
        "  ${missing_list}\n"
        "Mods statically link libc++ but resolve these against libbeatsaber-hook, so this is an ABI "
        "break for them. Restore the exports (libc++ must not be excluded from the dynamic symbols, "
        "so '-Wl,--exclude-libs,ALL' is not an option) or remove the symbols from "
        "${EXPORTS_FILE} only if the change is meant to be released as an ABI break.")
endif()

if(leaked_symbols)
    list(LENGTH leaked_symbols leaked_count)
    string(REPLACE ";" "\n  " leaked_list "${leaked_symbols}")
    message(FATAL_ERROR
        "${TARGET_FILE} exports ${leaked_count} symbol(s) of a statically linked library:\n"
        "  ${leaked_list}\n"
        "Those symbols would interpose on the copies other mods link, and the other way around. Pass "
        "'-Wl,--exclude-libs,<archive name>' for the archive, which shared_setup does for every "
        "statically linked dependency it finds.")
endif()
