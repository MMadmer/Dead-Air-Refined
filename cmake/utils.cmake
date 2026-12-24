include_guard()

function(target_sources_grouped)
    cmake_parse_arguments(
        PARSED_ARGS
        ""
        "TARGET;NAME;SCOPE"
        "FILES"
        ${ARGN}
    )

    if(NOT PARSED_ARGS_TARGET)
        message(FATAL_ERROR "You must provide a target name")
    endif()

    if(NOT PARSED_ARGS_NAME)
        message(FATAL_ERROR "You must provide a source group name")
    endif()

    if(NOT PARSED_ARGS_SCOPE)
        set(PARSED_ARGS_SCOPE PRIVATE)
    endif()

    target_sources(${PARSED_ARGS_TARGET} ${PARSED_ARGS_SCOPE} ${PARSED_ARGS_FILES})

    source_group(${PARSED_ARGS_NAME} FILES ${PARSED_ARGS_FILES})
endfunction()

# The commit, the branch and the day of the commit, as __DATE__ writes one: "Dec 24 2026".
function(query_git_info output_sha output_branch output_date)
    execute_process(COMMAND git rev-parse --verify HEAD
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        OUTPUT_VARIABLE GIT_SHA1
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )

    execute_process(COMMAND git rev-parse --abbrev-ref HEAD
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        OUTPUT_VARIABLE GIT_BRANCH
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )

    execute_process(COMMAND git log -1 --format=%ct
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        OUTPUT_VARIABLE GIT_TIME
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )

    # (A worktree made by the Git of Windows is no repository for the one of a Linux beside it.)
    if (NOT GIT_SHA1)
        set(GIT_SHA1 "unknown")
        set(GIT_BRANCH "unknown")
    else()
        set(ENV{SOURCE_DATE_EPOCH} "${GIT_TIME}")
    endif()
    string(TIMESTAMP GIT_DATE "%b %d %Y" UTC)
    unset(ENV{SOURCE_DATE_EPOCH})
    set(${output_sha} ${GIT_SHA1} PARENT_SCOPE)
    set(${output_branch} ${GIT_BRANCH} PARENT_SCOPE)
    set(${output_date} ${GIT_DATE} PARENT_SCOPE)
endfunction()
