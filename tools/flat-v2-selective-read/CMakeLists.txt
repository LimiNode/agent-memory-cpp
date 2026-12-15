cmake_minimum_required(VERSION 3.20)
project(flat_v2_selective_read LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(AGENT_MEMORY_ENABLE_MDBX ON)
set(AGENT_MEMORY_ENABLE_JSON OFF)
set(AGENT_MEMORY_BUILD_TESTS OFF)
set(AGENT_MEMORY_BUILD_EXAMPLES OFF)
set(AGENT_MEMORY_BUILD_BENCHMARKS OFF)
set(AGENT_MEMORY_MDBX_DEPS_MODE BUNDLED)
get_filename_component(project_source "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
find_package(Git REQUIRED)
execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD WORKING_DIRECTORY "${project_source}"
    OUTPUT_VARIABLE source_commit OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/selective.cpp" driver_sha)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/selective.cpp")

add_subdirectory("${project_source}" agent-memory EXCLUDE_FROM_ALL)
add_executable(flat-v2-selective-read selective.cpp)
target_include_directories(flat-v2-selective-read PRIVATE
    "${project_source}/src/agent_memory/infrastructure/mdbx")
target_link_libraries(flat-v2-selective-read PRIVATE
    agent_memory::agent_memory mdbx_containers::mdbx_containers)
target_compile_definitions(flat-v2-selective-read PRIVATE
    SELECTIVE_SOURCE_COMMIT="${source_commit}" SELECTIVE_DRIVER_SHA="${driver_sha}")
if(WIN32)
    target_link_libraries(flat-v2-selective-read PRIVATE psapi)
endif()
