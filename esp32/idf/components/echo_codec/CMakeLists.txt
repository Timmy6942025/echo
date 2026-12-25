set(ECHO_SRC_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../../src")
set(ECHO_WRAP_DIR "${CMAKE_CURRENT_BINARY_DIR}/wrappers")

set(ECHO_FLAGS_TINY
    "-DECHO_PREFIX=tiny_"
    "-DECHO_HIBITS=11"
    "-DECHO_HIBITS_HI=8"
    "-DECHO_MATCH_BITS=13"
    "-DECHO_MATCH_CANDS=2"
    "-DECHO_MATCH_VMAX=32"
    "-DECHO_APM1_SHIFT=5"
    "-DECHO_APM1_CTX=0"
    "-DECHO_HIST_MAX=(1u<<20)"
    "-DECHO_DROP=ECHO_DROP_LITE")

set(ECHO_FLAGS_BALANCED
    "-DECHO_PREFIX=balanced_"
    "-DECHO_HIBITS=12"
    "-DECHO_HIBITS_HI=9"
    "-DECHO_MATCH_BITS=15"
    "-DECHO_MATCH_CANDS=3"
    "-DECHO_MATCH_VMAX=64"
    "-DECHO_APM1_SHIFT=4"
    "-DECHO_APM1_CTX=0"
    "-DECHO_HIST_MAX=(1u<<20)"
    "-DECHO_DROP=ECHO_DROP_FAST")

set(ECHO_FLAGS_MAX
    "-DECHO_PREFIX=max_"
    "-DECHO_HIBITS=13"
    "-DECHO_HIBITS_HI=10"
    "-DECHO_MATCH_BITS=16"
    "-DECHO_MATCH_CANDS=3"
    "-DECHO_MATCH_VMAX=64"
    "-DECHO_APM1_SHIFT=2"
    "-DECHO_APM1_CTX=0"
    "-DECHO_HIST_MAX=(1u<<20)"
    "-DECHO_DROP=0u")

set(ECHO_WRAPPERS)
foreach(prof tiny balanced max)
    foreach(src echo proto session numeric)
        list(APPEND ECHO_WRAPPERS "${ECHO_WRAP_DIR}/${src}_${prof}.c")
    endforeach()
endforeach()

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    file(MAKE_DIRECTORY "${ECHO_WRAP_DIR}")
    foreach(prof tiny balanced max)
        if(prof STREQUAL "tiny")
            set(prof_flags ${ECHO_FLAGS_TINY})
        elseif(prof STREQUAL "balanced")
            set(prof_flags ${ECHO_FLAGS_BALANCED})
        else()
            set(prof_flags ${ECHO_FLAGS_MAX})
        endif()
        foreach(src echo proto session numeric)
            set(wrapper "${ECHO_WRAP_DIR}/${src}_${prof}.c")
            file(WRITE "${wrapper}" "#include \"rename.h\"\n#include \"${src}.c\"\n")
            set_source_files_properties("${wrapper}" PROPERTIES COMPILE_OPTIONS
                "${prof_flags};-Os;-ffunction-sections;-fdata-sections")
        endforeach()
    endforeach()

    set_source_files_properties("${ECHO_SRC_DIR}/fb.c" PROPERTIES COMPILE_OPTIONS
        "-Os;-ffunction-sections;-fdata-sections;-DORDER=3;-DHASHBITS=12;-DSEED=2;-DMAXTOT=8192;-DRECIP=0;-DSCANV=1;-DLAST=1;-DCFG_ID=44")
endif()

idf_component_register(
    SRCS ${ECHO_WRAPPERS} "echo_profiles.c" "${ECHO_SRC_DIR}/fb.c"
    INCLUDE_DIRS "${ECHO_SRC_DIR}" "."
)
