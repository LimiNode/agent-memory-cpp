cmake_minimum_required(VERSION 3.20)
project(pm1 LANGUAGES CXX)

enable_testing()
set(AGENT_MEMORY_BUILD_TESTS OFF CACHE BOOL "")
set(AGENT_MEMORY_ENABLE_MDBX ON CACHE BOOL "")
set(AGENT_MEMORY_ENABLE_JSON OFF CACHE BOOL "")
add_subdirectory(../.. memory EXCLUDE_FROM_ALL)
add_executable(pm1_storage storage.cpp)
target_compile_features(pm1_storage PRIVATE cxx_std_17)
set_target_properties(pm1_storage PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(pm1_storage PRIVATE agent_memory::agent_memory agent_memory_mdbx_dependency)
if(MSVC)
    target_compile_options(pm1_storage PRIVATE /utf-8 /Zc:__cplusplus)
endif()
add_test(NAME pm1_storage COMMAND pm1_storage
    "${CMAKE_CURRENT_SOURCE_DIR}/messages.tsv" "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME pm1_conversation_boundary COMMAND pm1_storage
    "${CMAKE_CURRENT_SOURCE_DIR}/messages.tsv" "${CMAKE_CURRENT_BINARY_DIR}" --boundary)
add_test(NAME pm1_cached_boundary COMMAND pm1_storage
    "${CMAKE_CURRENT_SOURCE_DIR}/messages.tsv" "${CMAKE_CURRENT_BINARY_DIR}" --cached)
add_test(NAME pm1_stored_supports COMMAND pm1_storage
    "${CMAKE_CURRENT_SOURCE_DIR}/messages.tsv" "${CMAKE_CURRENT_BINARY_DIR}" --supports)
