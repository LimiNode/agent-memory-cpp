cmake_minimum_required(VERSION 3.20)
project(persistent-bm25-reconstruction LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The experiment embeds the current library; it adds no installed surface.
set(AGENT_MEMORY_ENABLE_MDBX ON)
set(AGENT_MEMORY_ENABLE_JSON OFF)
set(AGENT_MEMORY_BUILD_TESTS OFF)
set(AGENT_MEMORY_BUILD_EXAMPLES OFF)
set(AGENT_MEMORY_BUILD_BENCHMARKS OFF)
set(AGENT_MEMORY_MDBX_DEPS_MODE BUNDLED)
get_filename_component(project_source "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_subdirectory("${project_source}" agent-memory EXCLUDE_FROM_ALL)
find_package(Threads REQUIRED)
find_package(Git REQUIRED)
execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
    WORKING_DIRECTORY "${project_source}"
    OUTPUT_VARIABLE source_commit
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
)

set(backends "${project_source}/src/agent_memory/infrastructure/mdbx")
include(source-views.cmake)
add_executable(persistent-bm25-reconstruction
    reconstruct.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/profiled_flat.cpp"
)
target_include_directories(persistent-bm25-reconstruction PRIVATE
    "${backends}"
    "${CMAKE_CURRENT_BINARY_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)
target_link_libraries(persistent-bm25-reconstruction PRIVATE
    agent_memory::agent_memory
    mdbx_containers::mdbx_containers
    Threads::Threads
)
target_compile_definitions(persistent-bm25-reconstruction PRIVATE
    PERSISTENT_BM25_SOURCE_COMMIT="${source_commit}"
)
if(WIN32)
    target_link_libraries(persistent-bm25-reconstruction PRIVATE psapi)
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
enable_testing()
add_test(NAME persistent_bm25_reconstruction_controls
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/run.py"
        --binary "$<TARGET_FILE:persistent-bm25-reconstruction>" --self-test
)
set_tests_properties(persistent_bm25_reconstruction_controls PROPERTIES TIMEOUT 90)
