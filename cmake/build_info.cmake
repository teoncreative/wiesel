# Writes the commit and branch of SOURCE and the time into the source file OUT.
# Only when one of the two or the code is newer than OUT, or every build would
# link all programs again just for the time.
set(engine_paths wiesel editor runtime libs vendor tools cmake CMakeLists.txt)

function(run_git result)
    execute_process(
            COMMAND git --no-optional-locks ${ARGN}
            WORKING_DIRECTORY ${SOURCE}
            OUTPUT_VARIABLE output
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET)
    set(${result} "${output}" PARENT_SCOPE)
endfunction()

run_git(commit rev-parse --short HEAD)
if(commit)
    run_git(branch rev-parse --abbrev-ref HEAD)
    run_git(changes status --porcelain -- ${engine_paths})
    if(changes)
        string(APPEND commit "+")
    endif()
else()
    # Where git does not run, whoever starts the build can tell
    set(commit "$ENV{WIESEL_GIT_COMMIT}")
    set(branch "$ENV{WIESEL_GIT_BRANCH}")
endif()
set(script_api "")
if(EXISTS ${SOURCE}/wiesel/assets/scripts/Internals.cs)
    file(READ ${SOURCE}/wiesel/assets/scripts/Internals.cs script_api)
    string(REPLACE "\r" "" script_api "${script_api}")
    string(SHA256 script_api "${script_api}")
endif()
set(built_from "// ${commit} ${branch} ${script_api}")

set(current OFF)
if(EXISTS ${OUT})
    file(STRINGS ${OUT} first_line LIMIT_COUNT 1)
    if(first_line STREQUAL built_from)
        set(current ON)
    endif()
endif()
if(current)
    set(patterns)
    foreach(folder wiesel/src wiesel/include editor runtime libs cmake)
        foreach(extension cc cpp h txt cmake)
            list(APPEND patterns ${SOURCE}/${folder}/*.${extension})
        endforeach()
    endforeach()
    file(GLOB_RECURSE sources ${patterns} ${SOURCE}/CMakeLists.txt)
    foreach(source ${sources})
        if(${source} IS_NEWER_THAN ${OUT})
            set(current OFF)
            break()
        endif()
    endforeach()
endif()

if(NOT current)
    string(TIMESTAMP time "%Y-%m-%d %H:%M" UTC)
    file(WRITE ${OUT} "${built_from}
// Written by cmake/build_info.cmake
#include \"util/w_build_info.h\"

namespace wiesel {

const BuildInfo kBuildInfo = {
    .commit = \"${commit}\",
    .branch = \"${branch}\",
    .time = \"${time}\",
    .script_api = \"${script_api}\",
};

}  // namespace wiesel
")
endif()
