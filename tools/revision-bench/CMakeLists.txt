cmake_minimum_required(VERSION 3.20)
project(agent_memory_revision_bench LANGUAGES CXX)
find_package(agent_memory CONFIG REQUIRED)
add_executable(revision_bench main.cpp)
# The post-run byte counter inspects the closed fixture through the pinned
# container package. The public installed consumer has no such dependency.
target_link_libraries(revision_bench PRIVATE
    agent_memory::agent_memory mdbx_containers::mdbx_containers)
set_target_properties(revision_bench PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
