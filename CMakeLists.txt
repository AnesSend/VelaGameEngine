cmake_minimum_required(VERSION 3.24)

project(Vela VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "RelWithDebInfo" CACHE STRING "Build type" FORCE)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(VELA_BUILD_EDITOR "Build the Vela editor" ON)
option(VELA_BUILD_RUNTIME "Build the Vela runtime player" ON)
option(VELA_BUILD_TESTS "Build the Vela test suite" ON)
option(VELA_BUILD_CLI "Build the Vela command line tool" ON)
option(VELA_WARNINGS_AS_ERRORS "Treat Vela warnings as errors" ON)

include(VelaOptions)
include(VelaDependencies)
include(VelaShaders)

add_subdirectory(Engine)

if(VELA_BUILD_RUNTIME)
    add_subdirectory(Runtime)
endif()

if(VELA_BUILD_CLI)
    add_subdirectory(VelaCli)
endif()

if(VELA_BUILD_EDITOR)
    add_subdirectory(Editor)
endif()

if(VELA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(Tests)
endif()

message(STATUS "Vela ${PROJECT_VERSION} | build type: ${CMAKE_BUILD_TYPE} | compiler: ${CMAKE_CXX_COMPILER_ID}")
