# PatchPortSources.cmake
#
# Build-time patches to the port's code (see patches/README.md). The checkout
# in external/ACGC-Android-Port is never modified: each patched file is
# copied into the build folder, the patch is applied to the copy, and the
# copy is compiled in place of the original.
#
# The copy is redone at every configure, and CMake reconfigures by itself when
# a patch or its original file changes. A patch that no longer applies (after
# an upstream update) stops the configure with an error, so it cannot be
# dropped silently.

find_program(AC_PATCH_TOOL patch REQUIRED)
set(AC_PATCHED_DIR "${CMAKE_BINARY_DIR}/patched")

# ac_patch_port_source(<list variable> <patch file> <path inside DECOMP_ROOT>)
#
# Applies <patch file> (a unified diff with a/ and b/ prefixes, paths
# relative to DECOMP_ROOT) to a copy of <path>, and replaces the original
# with the copy in <list variable>.
function(ac_patch_port_source list_var patch_file relative_path)
    set(original "${DECOMP_ROOT}/${relative_path}")
    set(patched "${AC_PATCHED_DIR}/${relative_path}")
    set(scratch "${AC_PATCHED_DIR}/.scratch")

    if(NOT EXISTS "${original}")
        message(FATAL_ERROR "Patch ${patch_file}: ${relative_path} is not in the port")
    endif()

    # Patch a scratch copy, then update the compiled copy only if the result
    # changed, so a reconfigure does not rebuild it needlessly.
    file(REMOVE_RECURSE "${scratch}")
    get_filename_component(scratch_dir "${scratch}/${relative_path}" DIRECTORY)
    file(MAKE_DIRECTORY "${scratch_dir}")
    file(COPY_FILE "${original}" "${scratch}/${relative_path}")
    execute_process(
        COMMAND "${AC_PATCH_TOOL}" --forward --batch --silent -p1 -i "${patch_file}"
        WORKING_DIRECTORY "${scratch}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Patch ${patch_file} no longer applies to ${relative_path}:\n${output}")
    endif()
    get_filename_component(patched_dir "${patched}" DIRECTORY)
    file(MAKE_DIRECTORY "${patched_dir}")
    file(COPY_FILE "${scratch}/${relative_path}" "${patched}" ONLY_IF_DIFFERENT)
    file(REMOVE_RECURSE "${scratch}")

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${patch_file}" "${original}")

    set(sources ${${list_var}})
    list(FIND sources "${original}" index)
    if(index EQUAL -1)
        message(FATAL_ERROR "Patch ${patch_file}: ${relative_path} is not among the sources it should replace")
    endif()
    list(REMOVE_AT sources ${index})
    list(APPEND sources "${patched}")
    set(${list_var} ${sources} PARENT_SCOPE)

    get_filename_component(patch_name "${patch_file}" NAME)
    message(STATUS "Port patch: ${patch_name} -> ${relative_path}")
endfunction()
