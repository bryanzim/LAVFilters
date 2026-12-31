# Writes common/includes/version_rev.h the same way common/genversion.bat does.
# The header is included by the filters and by LAVFilters.iss.
#
# LAV_VERSION_BUILD is the number of upstream LAV Filters commits in this
# checkout since the last official release. Fetching a newer upstream/master
# does not raise the number until those commits are merged. origin/master is
# the fallback for a clone without that remote; it also carries this fork's
# own commits and merges, so it counts high. Neither clone has upstream tags,
# so the release base is the newest commit on that line that changed the
# version macros, which is the commit upstream tags.
function(lav_write_version_rev)
    find_package(Git QUIET)
    set(build_number 0)
    if(GIT_FOUND)
        set(line "")
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" rev-parse --verify --quiet "upstream/master^{commit}"
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
            OUTPUT_QUIET
            ERROR_QUIET
            RESULT_VARIABLE upstream_rc)
        if(upstream_rc EQUAL 0)
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" merge-base HEAD upstream/master
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                OUTPUT_VARIABLE merge_base
                OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET
                RESULT_VARIABLE merge_rc)
            if((merge_rc EQUAL 0) AND (merge_base MATCHES "^[0-9a-fA-F]+$"))
                set(line "${merge_base}")
            endif()
        else()
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" rev-parse --verify --quiet "origin/master^{commit}"
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                OUTPUT_QUIET
                ERROR_QUIET
                RESULT_VARIABLE origin_rc)
            if(origin_rc EQUAL 0)
                set(line "origin/master")
            endif()
        endif()
        if(NOT line STREQUAL "")
            set(base "")
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" describe --tags --abbrev=0 --match 0.* "${line}"
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                OUTPUT_VARIABLE describe_out
                OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET
                RESULT_VARIABLE describe_rc)
            if(describe_rc EQUAL 0 AND NOT describe_out STREQUAL "")
                set(base "${describe_out}")
            else()
                execute_process(
                    COMMAND "${GIT_EXECUTABLE}" log -1 --format=%H "${line}"
                            -G "define LAV_VERSION_"
                            -- common/includes/version.h
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    OUTPUT_VARIABLE base_out
                    OUTPUT_STRIP_TRAILING_WHITESPACE
                    ERROR_QUIET
                    RESULT_VARIABLE base_rc)
                if(base_rc EQUAL 0 AND base_out MATCHES "^[0-9a-fA-F]+$")
                    set(base "${base_out}")
                endif()
            endif()
            if(NOT base STREQUAL "")
                execute_process(
                    COMMAND "${GIT_EXECUTABLE}" rev-list --count "${base}..${line}"
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    OUTPUT_VARIABLE count_out
                    OUTPUT_STRIP_TRAILING_WHITESPACE
                    ERROR_QUIET
                    RESULT_VARIABLE count_rc)
                if(count_rc EQUAL 0 AND count_out MATCHES "^[0-9]+$")
                    set(build_number "${count_out}")
                endif()
            endif()
        endif()
    endif()

    set(header "${CMAKE_SOURCE_DIR}/common/includes/version_rev.h")
    set(contents "#define LAV_VERSION_BUILD ${build_number}\n")
    if(EXISTS "${header}")
        file(READ "${header}" current)
        if(current STREQUAL contents)
            return()
        endif()
    endif()
    file(WRITE "${header}" "${contents}")
endfunction()
