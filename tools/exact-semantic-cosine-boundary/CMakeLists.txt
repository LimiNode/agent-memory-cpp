cmake_minimum_required(VERSION 3.20)
project(exact_semantic_cosine_boundary LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Standalone experiment; none of these switches changes production defaults.
set(AGENT_MEMORY_ENABLE_MDBX ON)
set(AGENT_MEMORY_ENABLE_JSON OFF)
set(AGENT_MEMORY_BUILD_TESTS OFF)
set(AGENT_MEMORY_BUILD_EXAMPLES OFF)
set(AGENT_MEMORY_BUILD_BENCHMARKS OFF)
set(AGENT_MEMORY_MDBX_DEPS_MODE BUNDLED)
get_filename_component(project_source "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_subdirectory("${project_source}" agent-memory EXCLUDE_FROM_ALL)

find_package(Git REQUIRED)
execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
    WORKING_DIRECTORY "${project_source}"
    OUTPUT_VARIABLE source_commit
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
)
add_executable(exact-semantic-cosine-boundary cosine_boundary.cpp)
target_include_directories(exact-semantic-cosine-boundary PRIVATE
    "${project_source}/tests/infrastructure/mdbx"
)
target_link_libraries(exact-semantic-cosine-boundary PRIVATE
    agent_memory::agent_memory mdbx_containers::mdbx_containers
)
target_compile_definitions(exact-semantic-cosine-boundary PRIVATE
    COSINE_BOUNDARY_SOURCE_COMMIT="${source_commit}"
)
if(MSVC)
    target_compile_options(exact-semantic-cosine-boundary PRIVATE /W4 /Zc:__cplusplus)
else()
    target_compile_options(exact-semantic-cosine-boundary PRIVATE -Wall -Wextra -Wpedantic)
endif()
