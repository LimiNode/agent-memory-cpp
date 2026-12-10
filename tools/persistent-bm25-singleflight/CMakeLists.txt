cmake_minimum_required(VERSION 3.20)
project(persistent_bm25_singleflight LANGUAGES CXX)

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
add_subdirectory("${project_source}" agent-memory EXCLUDE_FROM_ALL)

find_package(Git REQUIRED)
find_package(Threads REQUIRED)
execute_process(
    COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
    WORKING_DIRECTORY "${project_source}"
    OUTPUT_VARIABLE source_commit
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
)

set(backends "${project_source}/src/agent_memory/infrastructure/mdbx")
include("${project_source}/tools/persistent-bm25-reconstruction/source-views.cmake")

add_executable(persistent-bm25-singleflight singleflight.cpp)
set(runner_source "${CMAKE_CURRENT_SOURCE_DIR}/singleflight.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${runner_source}")
file(SHA256 "${runner_source}" runner_sha256)
file(SHA256 "${CMAKE_CURRENT_BINARY_DIR}/shared_rank.hpp" scorer_sha256)
target_include_directories(persistent-bm25-singleflight PRIVATE
    "${project_source}/src"
    "${CMAKE_CURRENT_BINARY_DIR}"
    "${project_source}/tools/persistent-bm25-reconstruction"
)
target_link_libraries(persistent-bm25-singleflight PRIVATE
    agent_memory::agent_memory
    mdbx_containers::mdbx_containers
    Threads::Threads
)
target_compile_definitions(persistent-bm25-singleflight PRIVATE
    PERSISTENT_BM25_SOURCE_COMMIT="${source_commit}"
    PERSISTENT_BM25_RUNNER_SHA256="${runner_sha256}"
    PERSISTENT_BM25_SCORER_SHA256="${scorer_sha256}"
)
if(WIN32)
    target_link_libraries(persistent-bm25-singleflight PRIVATE psapi)
endif()
if(MSVC)
    target_compile_options(persistent-bm25-singleflight PRIVATE /W4 /Zc:__cplusplus)
else()
    target_compile_options(persistent-bm25-singleflight PRIVATE -Wall -Wextra)
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
enable_testing()
add_test(NAME persistent_bm25_singleflight_controls
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/run.py"
        --binary "$<TARGET_FILE:persistent-bm25-singleflight>" --self-test
)
set_tests_properties(persistent_bm25_singleflight_controls PROPERTIES TIMEOUT 120)
