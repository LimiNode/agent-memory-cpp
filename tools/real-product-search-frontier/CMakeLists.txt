cmake_minimum_required(VERSION 3.20)
project(real_product_search_frontier LANGUAGES CXX)

set(AGENT_MEMORY_ENABLE_MDBX ON)
set(AGENT_MEMORY_BUILD_TESTS OFF)
add_subdirectory(../.. agent-memory)

add_executable(real_product_search_frontier frontier.cpp)
target_compile_features(real_product_search_frontier PRIVATE cxx_std_17)
set_target_properties(real_product_search_frontier PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(real_product_search_frontier PRIVATE
    agent_memory agent_memory_mdbx_dependency)
