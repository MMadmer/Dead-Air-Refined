# The small files of a module are compiled in batches, each batch one unit: the headers are read once for eight files.
#
# A file's batch is told by its name, so that a file added or removed changes one batch and no other. A file over 48 KB is
# a unit of its own. What two files of a batch call the same is an error of the compiler: rename one of them, or set
# SKIP_UNITY_BUILD_INCLUSION on a file whose private names are the usual ones (State, load, ready).
include_guard()

option(XRAY_BATCHES "Compile the engine's small files in batches" ON)

function(xray_batches target)
    if (NOT XRAY_BATCHES)
        return()
    endif()
    get_target_property(folder ${target} SOURCE_DIR)
    get_target_property(sources ${target} SOURCES)

    set(small "")
    foreach (source IN LISTS sources)
        if (NOT source MATCHES "\\.cpp$" OR source MATCHES "\\$<")
            continue()
        endif()
        get_filename_component(path "${source}" ABSOLUTE BASE_DIR "${folder}")
        get_source_file_property(alone "${path}" TARGET_DIRECTORY ${target} SKIP_UNITY_BUILD_INCLUSION)
        file(SIZE "${path}" size)
        if (size GREATER 49152)
            set_source_files_properties("${path}" TARGET_DIRECTORY ${target} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
        elseif (NOT alone)
            list(APPEND small "${path}")
        endif()
    endforeach()

    # (The number of batches moves by whole steps, so that it seldom moves.)
    list(LENGTH small count)
    math(EXPR batches "((${count} + 63) / 64) * 8")
    foreach (path IN LISTS small)
        get_filename_component(name "${path}" NAME)
        string(MD5 hash "${name}")
        string(SUBSTRING "${hash}" 0 6 hash)
        math(EXPR batch "0x${hash} % ${batches}")
        set_source_files_properties("${path}" TARGET_DIRECTORY ${target} PROPERTIES UNITY_GROUP "${batch}")
    endforeach()
    set_target_properties(${target} PROPERTIES UNITY_BUILD ON UNITY_BUILD_MODE GROUP)
    if (MSVC)
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/bigobj>)
    endif()
endfunction()
