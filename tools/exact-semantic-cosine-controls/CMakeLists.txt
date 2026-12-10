cmake_minimum_required(VERSION 3.20)
project(exact_semantic_cosine_controls LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Compile the existing in-memory implementation as a separate FP32-output
# control without bringing storage, packages or benchmarks into this target.
get_filename_component(repo "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(core "${repo}/src/agent_memory")
find_package(Git REQUIRED)
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
    WORKING_DIRECTORY "${repo}" OUTPUT_VARIABLE source_commit
    OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)

add_executable(exact-semantic-cosine-controls controls.cpp
    "${core}/domain/Identifiers.cpp"
    "${core}/domain/Metadata.cpp"
    "${core}/domain/MetadataFilter.cpp"
    "${core}/embedding/embedding_types.cpp"
    "${core}/index/ExactVectorIndex.cpp"
    "${core}/index/IVectorIndex.cpp"
    "${core}/index/VectorSimilarityComputer.cpp")
target_include_directories(exact-semantic-cosine-controls PRIVATE "${repo}/src")
target_compile_definitions(exact-semantic-cosine-controls PRIVATE
    AGENT_MEMORY_COSINE_CONTROL_SOURCE="${source_commit}")
if(MSVC)
    target_compile_options(exact-semantic-cosine-controls PRIVATE /W4 /fp:strict /Zc:__cplusplus)
else()
    target_compile_options(exact-semantic-cosine-controls PRIVATE
        -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off)
endif()

enable_testing()
add_test(NAME exact_semantic_cosine_controls
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/oracle.py"
        "$<TARGET_FILE:exact-semantic-cosine-controls>" "${source_commit}")
