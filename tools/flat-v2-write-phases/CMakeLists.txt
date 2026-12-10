cmake_minimum_required(VERSION 3.20)
project(flat_v2_write_phases LANGUAGES CXX)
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
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(Threads REQUIRED)
set(backend "${project_source}/src/agent_memory/infrastructure/mdbx")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${backend}/MdbxPersistentLexicalIndex.cpp"
    "${backend}/MdbxPersistentLexicalIndex.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/generate.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/phases.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/profile.hpp"
)
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/generate.py"
        "${backend}" "${CMAKE_CURRENT_BINARY_DIR}"
    COMMAND_ERROR_IS_FATAL ANY
)
execute_process(
    COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
    WORKING_DIRECTORY "${project_source}"
    OUTPUT_VARIABLE source_commit
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
)
file(SHA256 "${CMAKE_CURRENT_BINARY_DIR}/profiled_flat.cpp" generated_sha)
file(SHA256 "${CMAKE_CURRENT_BINARY_DIR}/profiled_flat.hpp" generated_header_sha)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/phases.cpp" runner_sha)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/profile.hpp" profile_sha)

add_subdirectory("${project_source}" agent-memory EXCLUDE_FROM_ALL)
add_executable(flat-v2-write-phases phases.cpp "${CMAKE_CURRENT_BINARY_DIR}/profiled_flat.cpp")
target_include_directories(flat-v2-write-phases PRIVATE
    "${backend}" "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(flat-v2-write-phases PRIVATE
    agent_memory::agent_memory mdbx_containers::mdbx_containers Threads::Threads)
if(WIN32)
    target_link_libraries(flat-v2-write-phases PRIVATE psapi)
endif()
target_compile_definitions(flat-v2-write-phases PRIVATE
    SOURCE_COMMIT="${source_commit}"
    GENERATED_SHA="${generated_sha}"
    GENERATED_HEADER_SHA="${generated_header_sha}"
    RUNNER_SHA="${runner_sha}"
    PROFILE_SHA="${profile_sha}"
)
if(MSVC)
    target_compile_options(flat-v2-write-phases PRIVATE /Zc:__cplusplus)
endif()

enable_testing()
add_test(NAME flat_v2_write_phase_controls
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/run.py"
        --binary "$<TARGET_FILE:flat-v2-write-phases>" --self-test)
set_tests_properties(flat_v2_write_phase_controls PROPERTIES TIMEOUT 120)
