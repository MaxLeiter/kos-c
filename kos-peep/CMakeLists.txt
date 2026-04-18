cmake_minimum_required(VERSION 3.16)
project(kos-peep C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON) # strdup / strcasecmp / setenv on macOS + glibc

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

add_compile_options(-Wall -Wno-unused-parameter -Wno-unused-variable
                    -Wno-unused-function -Wno-parentheses
                    -Wno-dangling-else -Wno-pointer-sign)

# Find awk for turning the .def rule files into C string-literal .rul
# headers that main.c #includes.
find_program(AWK_BIN NAMES awk gawk REQUIRED)

set(RULES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/rules)
set(GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${GEN_DIR})

foreach(def_base peeph-z80 peeph)
    add_custom_command(
        OUTPUT  ${GEN_DIR}/${def_base}.rul
        COMMAND ${AWK_BIN} -f ${RULES_DIR}/peeph.awk
                ${RULES_DIR}/${def_base}.def > ${GEN_DIR}/${def_base}.rul
        DEPENDS ${RULES_DIR}/${def_base}.def ${RULES_DIR}/peeph.awk
        COMMENT "Generating ${def_base}.rul"
    )
    list(APPEND GEN_RULES ${GEN_DIR}/${def_base}.rul)
endforeach()

add_custom_target(kos_peep_rules ALL DEPENDS ${GEN_RULES})

add_executable(kos-peep
    src/main.c
    src/shims/kos_peep_shim.c
    src/vendor/SDCCpeeph.c
    src/vendor/SDCChasht.c
    src/vendor/SDCCset.c
    src/vendor/NewAlloc.c
    src/vendor/peep.c
)
add_dependencies(kos-peep kos_peep_rules)

target_include_directories(kos-peep PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${GEN_DIR}
)

install(TARGETS kos-peep RUNTIME DESTINATION bin)
