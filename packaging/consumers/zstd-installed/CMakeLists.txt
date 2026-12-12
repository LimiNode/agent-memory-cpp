cmake_minimum_required(VERSION 3.20)
project(agent_memory_zstd_installed_consumer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(agent_memory CONFIG REQUIRED)
option(AGENT_MEMORY_CONSUMER_EXPECT_MDBX "Require MDBX in the installed package" OFF)
if(NOT agent_memory_ENABLE_ZSTD)
    message(FATAL_ERROR "The installed package does not enable Zstd")
endif()
if((AGENT_MEMORY_CONSUMER_EXPECT_MDBX AND NOT agent_memory_ENABLE_MDBX) OR
   (agent_memory_ENABLE_MDBX AND NOT AGENT_MEMORY_CONSUMER_EXPECT_MDBX))
    message(FATAL_ERROR "The installed package does not match the expected MDBX feature profile")
endif()

enable_testing()
add_executable(agent_memory_zstd_installed_consumer consumer.cpp)
target_link_libraries(agent_memory_zstd_installed_consumer PRIVATE agent_memory::agent_memory)
target_compile_features(agent_memory_zstd_installed_consumer PRIVATE cxx_std_17)
add_test(NAME zstd_round_trip COMMAND agent_memory_zstd_installed_consumer)

if(AGENT_MEMORY_CONSUMER_EXPECT_MDBX)
    add_executable(agent_memory_zstd_mdbx_installed_consumer ../common/mdbx_consumer.cpp)
    target_link_libraries(agent_memory_zstd_mdbx_installed_consumer PRIVATE agent_memory::agent_memory)
    target_compile_features(agent_memory_zstd_mdbx_installed_consumer PRIVATE cxx_std_17)
    add_test(NAME mdbx_round_trip COMMAND agent_memory_zstd_mdbx_installed_consumer)
endif()
