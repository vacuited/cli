cmake_minimum_required(VERSION 3.25)

project(caelestia-cli LANGUAGES CXX)

find_package(caelestia REQUIRED)
# Fall back cleanly when building from a tagless/shallow clone or tarball.
if(NOT DEFINED VERSION)
    execute_process(COMMAND git describe --tags --abbrev=0
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE _caelestia_git_tag
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if("${_caelestia_git_tag}" STREQUAL "")
        set(VERSION "1.1.4")
    endif()
    unset(_caelestia_git_tag)
endif()
if(NOT DEFINED GIT_REVISION)
    execute_process(COMMAND git rev-parse HEAD
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE _caelestia_git_rev
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if("${_caelestia_git_rev}" STREQUAL "")
        set(GIT_REVISION "unknown")
    endif()
    unset(_caelestia_git_rev)
endif()
caelestia_setup()
caelestia_setup_warnings()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options(-Wno-missing-designated-field-initializers)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_compile_options(-Wno-missing-field-initializers)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network DBus)
qt_standard_project_setup()

find_package(ftxui 7 REQUIRED)

option(BUILD_TESTING "Build tests" OFF)
option(CAELESTIA_DEV_COMMANDS "Enable commands intended for CI/dev builds only" OFF)

add_subdirectory(src)

if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()

install(FILES completions/caelestia.fish
    DESTINATION "${CMAKE_INSTALL_DATADIR}/fish/vendor_completions.d"
)
install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/caelestia-cli")
