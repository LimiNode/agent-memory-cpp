cmake_minimum_required(VERSION 3.20)
project(compact_search_api_sketch LANGUAGES CXX)

option(AGENT_MEMORY_ENABLE_JSON "Build optional dataset readers" OFF)
# Opt in for this standalone research consumer only, not for normal builds.
set(AGENT_MEMORY_BUILD_RESEARCH_TESTS ON)
add_subdirectory(../.. agent-memory EXCLUDE_FROM_ALL)
add_executable(compact_search_api_sketch usage.cpp)
set_target_properties(compact_search_api_sketch PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
target_link_libraries(compact_search_api_sketch PRIVATE agent_memory::agent_memory)
if(MSVC)
    target_compile_options(compact_search_api_sketch PRIVATE /W4 /Zc:__cplusplus)
else()
    target_compile_options(compact_search_api_sketch PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()
add_test(NAME compact_search_api_sketch COMMAND compact_search_api_sketch)
