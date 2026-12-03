# SPDX-License-Identifier: GPL-3.0-or-later

# A build with no languages and no targets, which the mutex_definition tests
# configure (tests/CMakeLists.txt, cmake/mutex_definition_test.cmake). It
# includes cmake/mutex_definition.cmake as the top-level CMakeLists.txt does,
# and `dependency` stands for a fetched dependency. README.md says what each
# CASE shows.
cmake_minimum_required(VERSION 3.24)
project(mutex_definition_fixture LANGUAGES NONE)

# The definition every directory must have, written out here and not taken
# from the module: a change there to the macro's name or to its condition
# fails the `after` and `function` cases until this line is changed on
# purpose.
set(expected
    "$<$<OR:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>:_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR>")

if(CASE STREQUAL "before")
    add_subdirectory(dependency)
    include("${MODULE}")
elseif(CASE STREQUAL "child")
    # `dependency` includes the module, and this directory does not.
    add_subdirectory(dependency)
elseif(CASE STREQUAL "function")
    # An include() inside a function is still an include of this directory.
    function(include_the_module)
        include("${MODULE}")
    endfunction()
    include_the_module()
    add_subdirectory(dependency)
else()
    include("${MODULE}")
    add_subdirectory(dependency)
endif()

if(CASE STREQUAL "root")
    # As when the definition is made for some targets and not for the directory.
    set_property(DIRECTORY PROPERTY COMPILE_DEFINITIONS "")
endif()

if(CASE MATCHES "^(after|function)$")
    foreach(directory IN ITEMS "${CMAKE_CURRENT_SOURCE_DIR}" dependency dependency/inner)
        # Among them, not all of them: a toolchain file may add its own.
        get_property(definitions DIRECTORY "${directory}" PROPERTY COMPILE_DEFINITIONS)
        if(NOT expected IN_LIST definitions)
            message(FATAL_ERROR "The compile definitions of ${directory} are\n"
                "  ${definitions}\n"
                "and among them is not, as this fixture expects of cmake/mutex_definition.cmake,\n"
                "  ${expected}")
        endif()
    endforeach()
endif()
