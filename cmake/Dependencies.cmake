# cmake/Dependencies.cmake
#
# Realizes embedded_c_tech_spec.md §10.1–§10.2 and base_tech_spec.md §3/§8:
#   1. Validates deps.json strictly against schemas/deps.schema.json (fails fast
#      naming the offending field; git submodules are disallowed).
#   2. Appends search_paths verbatim to CMAKE_PREFIX_PATH.
#   3. Links every pinned dependency from $WS_ROOT/ws-cache/libs/<name>/<pin>/ (falling back
#      to the single checkout in $WS_ROOT/ws-libs/<name>/) when $WS_ROOT
#      is set (failing loudly with "run sync" if unsynced, and verifying the
#      checked-out commit matches the manifest pin). When $WS_ROOT is unset
#      (clean CI), fetches into ${CMAKE_BINARY_DIR}/_deps/<name> — never into
#      the project source tree.
#
# Script-mode validation only:
#   cmake [-DREFLOW_DEPS_JSON=<path>] -P cmake/Dependencies.cmake

include_guard(GLOBAL)

if(NOT DEFINED REFLOW_DEPS_JSON OR REFLOW_DEPS_JSON STREQUAL "")
    set(REFLOW_DEPS_JSON "${CMAKE_CURRENT_LIST_DIR}/../deps.json")
endif()
if(NOT EXISTS "${REFLOW_DEPS_JSON}")
    message(FATAL_ERROR "deps.json validation failed: file: not found at ${REFLOW_DEPS_JSON}")
endif()
file(READ "${REFLOW_DEPS_JSON}" REFLOW_DEPS_JSON_TEXT)

function(_reflow_deps_fail field msg)
    message(FATAL_ERROR "deps.json validation failed: ${field}: ${msg}")
endfunction()

function(_reflow_deps_field_path out)
    if(ARGN STREQUAL "")
        set(${out} "<root>" PARENT_SCOPE)
    else()
        string(REPLACE ";" "." _p "${ARGN}")
        set(${out} "${_p}" PARENT_SCOPE)
    endif()
endfunction()

function(_reflow_deps_check_object json)
    cmake_parse_arguments(PARSE_ARGV 1 A "" "PATH;REQUIRED;ALLOWED" "")
    if(NOT DEFINED A_PATH)
        set(A_PATH "")
    endif()
    _reflow_deps_field_path(_fp ${A_PATH})
    if(A_REQUIRED STREQUAL "_none_")
        set(A_REQUIRED "")
    endif()
    string(JSON _t ERROR_VARIABLE _e TYPE "${json}" ${A_PATH})
    if(_e)
        _reflow_deps_fail("${_fp}" "field missing")
        return()
    endif()
    if(NOT _t STREQUAL "OBJECT")
        _reflow_deps_fail("${_fp}" "expected object, got ${_t}")
        return()
    endif()
    string(JSON _len LENGTH "${json}" ${A_PATH})
    set(_members "")
    if(_len GREATER 0)
        math(EXPR _last "${_len} - 1")
        foreach(_i RANGE ${_last})
            string(JSON _k MEMBER "${json}" ${A_PATH} ${_i})
            list(APPEND _members "${_k}")
        endforeach()
    endif()
    foreach(_req IN LISTS A_REQUIRED)
        if(NOT _req IN_LIST _members)
            _reflow_deps_fail("${_fp}.${_req}" "required field missing")
        endif()
    endforeach()
    foreach(_k IN LISTS A_ALLOWED)
        # allowed list checked below
    endforeach()
    foreach(_k IN LISTS _members)
        if(NOT _k IN_LIST A_ALLOWED)
            _reflow_deps_fail("${_fp}.${_k}" "unknown field (allowed: ${A_ALLOWED})")
        endif()
    endforeach()
endfunction()

function(_reflow_deps_check_string json)
    cmake_parse_arguments(PARSE_ARGV 1 A "NONEMPTY" "PATH" "")
    _reflow_deps_field_path(_fp ${A_PATH})
    string(JSON _t ERROR_VARIABLE _e TYPE "${json}" ${A_PATH})
    if(_e)
        _reflow_deps_fail("${_fp}" "required field missing")
        return()
    endif()
    if(NOT _t STREQUAL "STRING")
        _reflow_deps_fail("${_fp}" "expected string, got ${_t}")
        return()
    endif()
    string(JSON _v GET "${json}" ${A_PATH})
    if(A_NONEMPTY AND _v STREQUAL "")
        _reflow_deps_fail("${_fp}" "must not be empty")
    endif()
endfunction()

function(_reflow_deps_check_string_array json)
    cmake_parse_arguments(PARSE_ARGV 1 A "" "PATH" "")
    _reflow_deps_field_path(_fp ${A_PATH})
    string(JSON _t ERROR_VARIABLE _e TYPE "${json}" ${A_PATH})
    if(_e)
        _reflow_deps_fail("${_fp}" "required field missing")
        return()
    endif()
    if(NOT _t STREQUAL "ARRAY")
        _reflow_deps_fail("${_fp}" "expected array, got ${_t}")
        return()
    endif()
    string(JSON _len LENGTH "${json}" ${A_PATH})
    if(_len GREATER 0)
        math(EXPR _last "${_len} - 1")
        foreach(_i RANGE ${_last})
            set(_epath "${A_PATH};${_i}")
            _reflow_deps_field_path(_efp ${_epath})
            string(JSON _et ERROR_VARIABLE _ee TYPE "${json}" ${_epath})
            if(_ee OR NOT _et STREQUAL "STRING")
                _reflow_deps_fail("${_efp}" "expected non-empty string")
            endif()
            string(JSON _ev GET "${json}" ${_epath})
            if(_ev STREQUAL "")
                _reflow_deps_fail("${_efp}" "must not be empty")
            endif()
        endforeach()
    endif()
endfunction()

function(_reflow_deps_check_fetched_entry json)
    cmake_parse_arguments(PARSE_ARGV 1 A "" "PATH" "")
    _reflow_deps_field_path(_fp ${A_PATH})
    _reflow_deps_check_object("${json}" PATH "${A_PATH}"
        REQUIRED "type;url"
        ALLOWED "type;url;ref;tag")
    string(JSON _type GET "${json}" ${A_PATH} "type")
    if(NOT (_type STREQUAL "git" OR _type STREQUAL "fetchcontent"))
        _reflow_deps_fail("${_fp}.type"
            "invalid value '${_type}' (expected git|fetchcontent; submodules are disallowed per base §3)")
    endif()
    _reflow_deps_check_string("${json}" PATH "${A_PATH};url" NONEMPTY)
    string(JSON _len LENGTH "${json}" ${A_PATH})
    set(_members "")
    math(EXPR _last "${_len} - 1")
    foreach(_i RANGE ${_last})
        string(JSON _k MEMBER "${json}" ${A_PATH} ${_i})
        list(APPEND _members "${_k}")
    endforeach()
    set(_pins 0)
    foreach(_p ref tag)
        if(_p IN_LIST _members)
            math(EXPR _pins "${_pins} + 1")
            _reflow_deps_check_string("${json}" PATH "${A_PATH};${_p}" NONEMPTY)
        endif()
    endforeach()
    if(NOT _pins EQUAL 1)
        _reflow_deps_fail("${_fp}" "exactly one of 'ref' or 'tag' is required (found ${_pins})")
    endif()
endfunction()

function(_reflow_deps_check_system_entry json)
    cmake_parse_arguments(PARSE_ARGV 1 A "" "PATH" "")
    _reflow_deps_field_path(_fp ${A_PATH})
    _reflow_deps_check_object("${json}" PATH "${A_PATH}"
        REQUIRED "package"
        ALLOWED "package;version;components;fallback")
    _reflow_deps_check_string("${json}" PATH "${A_PATH};package" NONEMPTY)
    string(JSON _len LENGTH "${json}" ${A_PATH})
    set(_members "")
    math(EXPR _last "${_len} - 1")
    foreach(_i RANGE ${_last})
        string(JSON _k MEMBER "${json}" ${A_PATH} ${_i})
        list(APPEND _members "${_k}")
    endforeach()
    if("version" IN_LIST _members)
        _reflow_deps_check_string("${json}" PATH "${A_PATH};version")
    endif()
    if("components" IN_LIST _members)
        _reflow_deps_check_string_array("${json}" PATH "${A_PATH};components")
    endif()
    if("fallback" IN_LIST _members)
        _reflow_deps_check_fetched_entry("${json}" PATH "${A_PATH};fallback")
    endif()
endfunction()

function(_reflow_deps_validate_maps json map_name)
    set(map_path "third_party;${map_name}")
    string(JSON _t ERROR_VARIABLE _e TYPE "${json}" ${map_path})
    if(_e OR NOT _t STREQUAL "OBJECT")
        _reflow_deps_field_path(_fp ${map_path})
        _reflow_deps_fail("${_fp}" "expected object")
    endif()
    string(JSON _len LENGTH "${json}" ${map_path})
    if(_len GREATER 0)
        math(EXPR _last "${_len} - 1")
        foreach(_i RANGE ${_last})
            string(JSON _k MEMBER "${json}" ${map_path} ${_i})
            set(_epath "${map_path};${_k}")
            if(map_name STREQUAL "system_packages")
                _reflow_deps_check_system_entry("${json}" PATH "${_epath}")
            else()
                _reflow_deps_check_fetched_entry("${json}" PATH "${_epath}")
            endif()
        endforeach()
    endif()
endfunction()

function(_reflow_deps_validate json)
    string(JSON _t ERROR_VARIABLE _e TYPE "${json}")
    if(_e)
        _reflow_deps_fail("root" "invalid JSON (${_e})")
    endif()
    if(NOT _t STREQUAL "OBJECT")
        _reflow_deps_fail("root" "expected object, got ${_t}")
    endif()
    _reflow_deps_check_object("${json}" REQUIRED "third_party" ALLOWED "third_party")
    _reflow_deps_check_object("${json}" PATH "third_party"
        REQUIRED "dir;search_paths;external_libs;downloaded_libs;system_packages"
        ALLOWED "dir;search_paths;external_libs;downloaded_libs;system_packages")
    _reflow_deps_check_string("${json}" PATH "third_party;dir" NONEMPTY)
    _reflow_deps_check_string_array("${json}" PATH "third_party;search_paths")
    _reflow_deps_validate_maps("${json}" "external_libs")
    _reflow_deps_validate_maps("${json}" "downloaded_libs")
    _reflow_deps_validate_maps("${json}" "system_packages")
endfunction()

_reflow_deps_validate("${REFLOW_DEPS_JSON_TEXT}")

if(CMAKE_SCRIPT_MODE_FILE)
    return()
endif()

# --- append search_paths verbatim to CMAKE_PREFIX_PATH -----------------------
string(JSON _sp_len LENGTH "${REFLOW_DEPS_JSON_TEXT}" "third_party" "search_paths")
if(_sp_len GREATER 0)
    math(EXPR _sp_last "${_sp_len} - 1")
    foreach(_i RANGE ${_sp_last})
        string(JSON _sp GET "${REFLOW_DEPS_JSON_TEXT}" "third_party" "search_paths" ${_i})
        list(APPEND CMAKE_PREFIX_PATH "${_sp}")
    endforeach()
endif()

# --- resolve pinned dependencies (link from $WS_ROOT/ws-libs/ first) ---------
include(FetchContent)
find_package(Git QUIET)

set(_ws_root_env "$ENV{WS_ROOT}")
if(NOT _ws_root_env AND EXISTS "$ENV{HOME}/ws/ws-libs")
    set(_ws_root_env "$ENV{HOME}/ws")
endif()

set(_reflow_cmake_deps "")
set(_reflow_fc_names "")

function(_reflow_verify_git_pin name dir pin)
    if(NOT EXISTS "${dir}/.git")
        message(FATAL_ERROR
            "deps.json: '${name}' at ${dir} is not a git checkout (missing .git). "
            "Run '$WS_ROOT/ws-tools/sync.sh deps.json'.")
    endif()
    if(NOT GIT_EXECUTABLE)
        message(FATAL_ERROR
            "deps.json: git executable not found; cannot verify pinned ref '${pin}' for '${name}'.")
    endif()
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${dir}" rev-parse HEAD
        OUTPUT_VARIABLE _head
        RESULT_VARIABLE _rc1
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${dir}" rev-parse --verify "${pin}^{commit}"
        OUTPUT_VARIABLE _want
        RESULT_VARIABLE _rc2
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    # A branch pin follows origin; a local branch of that name may be older or missing.
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${dir}" rev-parse --verify "refs/remotes/origin/${pin}^{commit}"
        OUTPUT_VARIABLE _want_branch
        RESULT_VARIABLE _rc3
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(_rc1 EQUAL 0 AND _rc3 EQUAL 0 AND _head STREQUAL _want_branch)
        return()
    endif()
    if(NOT _rc1 EQUAL 0 OR NOT _rc2 EQUAL 0 OR NOT _head STREQUAL _want)
        message(FATAL_ERROR
            "deps.json: '${name}' at ${dir} does not match pinned ref '${pin}' "
            "(HEAD=${_head}, want=${_want}). Run '$WS_ROOT/ws-tools/sync.sh deps.json'.")
    endif()
endfunction()

function(_reflow_resolve_entry name url pin)
    if(_ws_root_env)
        # Prefer the per-version checkout: projects pinning different versions do not collide there.
        # Fall back to the single legacy checkout, which only matches the last synced pin.
        # Directory names are encoded as in ws-tools/sync.sh. Branch pins only exist in ws-libs/.
        string(REPLACE "%" "%25" _pin_dir "${pin}")
        string(REPLACE "/" "%2F" _pin_dir "${_pin_dir}")
        set(_synced "${_ws_root_env}/ws-cache/libs/${name}/${_pin_dir}")
        if(NOT EXISTS "${_synced}")
            set(_synced "${_ws_root_env}/ws-libs/${name}")
        endif()
        if(NOT EXISTS "${_synced}")
            message(FATAL_ERROR
                "deps.json: '${name}' @ '${pin}' is missing from ${_ws_root_env}/ws-cache/libs/ and ws-libs/. "
                "Run '$WS_ROOT/ws-tools/sync.sh deps.json' before configuring.")
        endif()
        _reflow_verify_git_pin("${name}" "${_synced}" "${pin}")
        set(REFLOW_LIB_${name}_SOURCE_DIR "${_synced}" PARENT_SCOPE)
        set(REFLOW_LIB_${name}_PIN "${pin}" PARENT_SCOPE)
        if(EXISTS "${_synced}/CMakeLists.txt")
            list(APPEND _reflow_cmake_deps "${name}")
            set(_reflow_cmake_deps "${_reflow_cmake_deps}" PARENT_SCOPE)
        endif()
    else()
        # Clean CI fallback (no $WS_ROOT): fetch into disposable build/_deps/, never source tree.
        set(_bd_src "${CMAKE_BINARY_DIR}/_deps/${name}-src")
        FetchContent_Declare(${name}
            GIT_REPOSITORY "${url}"
            GIT_TAG "${pin}"
            SOURCE_DIR "${_bd_src}")
        list(APPEND _reflow_fc_names "${name}")
        set(_reflow_fc_names "${_reflow_fc_names}" PARENT_SCOPE)
        set(REFLOW_LIB_${name}_SOURCE_DIR "${_bd_src}" PARENT_SCOPE)
        set(REFLOW_LIB_${name}_PIN "${pin}" PARENT_SCOPE)
    endif()
endfunction()

foreach(_map external_libs downloaded_libs)
    string(JSON _len LENGTH "${REFLOW_DEPS_JSON_TEXT}" "third_party" "${_map}")
    if(_len GREATER 0)
        math(EXPR _last "${_len} - 1")
        foreach(_i RANGE ${_last})
            string(JSON _name MEMBER "${REFLOW_DEPS_JSON_TEXT}" "third_party" "${_map}" ${_i})
            set(_epath "third_party;${_map};${_name}")
            string(JSON _url GET "${REFLOW_DEPS_JSON_TEXT}" ${_epath} "url")
            string(JSON _has_ref ERROR_VARIABLE _e GET "${REFLOW_DEPS_JSON_TEXT}" ${_epath} "ref")
            if(_e)
                string(JSON _pin GET "${REFLOW_DEPS_JSON_TEXT}" ${_epath} "tag")
            else()
                set(_pin "${_has_ref}")
            endif()
            _reflow_resolve_entry("${_name}" "${_url}" "${_pin}")
        endforeach()
    endif()
endforeach()

# system_packages -> find_package with pinned fallback (registered BEFORE materialisation
# so any fallback entry is populated / added cleanly alongside external_libs & downloaded_libs).
string(JSON _spkg_len LENGTH "${REFLOW_DEPS_JSON_TEXT}" "third_party" "system_packages")
if(_spkg_len GREATER 0)
    math(EXPR _last "${_spkg_len} - 1")
    foreach(_i RANGE ${_last})
        string(JSON _name MEMBER "${REFLOW_DEPS_JSON_TEXT}" "third_party" "system_packages" ${_i})
        set(_epath "third_party;system_packages;${_name}")
        string(JSON _pkg GET "${REFLOW_DEPS_JSON_TEXT}" ${_epath} "package")
        set(_find_args "${_pkg}")
        string(JSON _ver ERROR_VARIABLE _e GET "${REFLOW_DEPS_JSON_TEXT}" ${_epath} "version")
        if(NOT _e)
            list(APPEND _find_args "${_ver}")
        endif()
        list(APPEND _find_args QUIET)
        string(JSON _clen ERROR_VARIABLE _e LENGTH "${REFLOW_DEPS_JSON_TEXT}" ${_epath} "components")
        if(NOT _e AND _clen GREATER 0)
            list(APPEND _find_args COMPONENTS)
            math(EXPR _clast "${_clen} - 1")
            foreach(_ci RANGE ${_clast})
                string(JSON _comp GET "${REFLOW_DEPS_JSON_TEXT}" ${_epath} "components" ${_ci})
                list(APPEND _find_args "${_comp}")
            endforeach()
        endif()
        find_package(${_find_args})
        if(NOT ${_pkg}_FOUND)
            string(JSON _has_fb ERROR_VARIABLE _e GET "${REFLOW_DEPS_JSON_TEXT}" ${_epath} "fallback")
            if(_e)
                message(FATAL_ERROR "deps.json: system_packages.${_name}: find_package(${_pkg}) failed and no fallback is configured")
            endif()
            string(JSON _furl GET "${REFLOW_DEPS_JSON_TEXT}" ${_epath} "fallback" "url")
            string(JSON _has_ref ERROR_VARIABLE _e GET "${REFLOW_DEPS_JSON_TEXT}" ${_epath} "fallback" "ref")
            if(_e)
                string(JSON _fpin GET "${REFLOW_DEPS_JSON_TEXT}" ${_epath} "fallback" "tag")
            else()
                set(_fpin "${_has_ref}")
            endif()
            _reflow_resolve_entry("${_name}" "${_furl}" "${_fpin}")
        endif()
    endforeach()
endif()

# Wire CMSIS include dirs BEFORE configuring ws-hal-stm32f7-embedded-c (both $WS_ROOT and CI FetchContent).
if(DEFINED REFLOW_LIB_cmsis_device_f7_SOURCE_DIR AND DEFINED REFLOW_LIB_CMSIS_6_SOURCE_DIR)
    set(CMSIS_INCLUDE_DIRS
        "${REFLOW_LIB_cmsis_device_f7_SOURCE_DIR}/Include;${REFLOW_LIB_CMSIS_6_SOURCE_DIR}/CMSIS/Core/Include"
        CACHE STRING "CMSIS include dirs from deps.json" FORCE)
endif()

# Populate CI FetchContent entries if $WS_ROOT was absent.
# Order matters: silicon headers (CMSIS_6, cmsis_device_f7) first so Include/ dirs exist on disk
# before ws-hal configures, then ws-error-embedded-c and ws-io-embedded-c before their users, and skip Unity on cross-builds.
if(_reflow_fc_names)
    list(REMOVE_DUPLICATES _reflow_fc_names)
    if(CMAKE_CROSSCOMPILING)
        list(REMOVE_ITEM _reflow_fc_names "Unity")
    endif()
    set(_reflow_fc_ordered "")
    foreach(_prio IN ITEMS CMSIS_6 cmsis_device_f7 ws-error-embedded-c ws-io-embedded-c)
        if(_prio IN_LIST _reflow_fc_names)
            list(REMOVE_ITEM _reflow_fc_names "${_prio}")
            list(APPEND _reflow_fc_ordered "${_prio}")
        endif()
    endforeach()
    list(APPEND _reflow_fc_ordered ${_reflow_fc_names})
    foreach(_fc_dep IN LISTS _reflow_fc_ordered)
        FetchContent_MakeAvailable(${_fc_dep})
    endforeach()
endif()

# Add synced CMake-based dependencies from $WS_ROOT/ws-libs/ (ws-error, then ws-io, so the rest find them).
if(_reflow_cmake_deps)
    list(REMOVE_DUPLICATES _reflow_cmake_deps)
    foreach(_first IN ITEMS ws-io-embedded-c ws-error-embedded-c) # last one ends up first
        if(_first IN_LIST _reflow_cmake_deps)
            list(REMOVE_ITEM _reflow_cmake_deps "${_first}")
            list(PREPEND _reflow_cmake_deps "${_first}")
        endif()
    endforeach()
    foreach(_dep IN LISTS _reflow_cmake_deps)
        if(CMAKE_CROSSCOMPILING AND _dep STREQUAL "Unity")
            continue()
        endif()
        if(NOT TARGET ${_dep})
            add_subdirectory("${REFLOW_LIB_${_dep}_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/_deps/${_dep}")
        endif()
    endforeach()
endif()
