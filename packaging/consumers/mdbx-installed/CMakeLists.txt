cmake_minimum_required(VERSION 3.20)
project(agent_memory_mdbx_installed_consumer LANGUAGES CXX)

find_package(agent_memory CONFIG REQUIRED)
include("${CMAKE_CURRENT_LIST_DIR}/../common/verify_public_header_manifest.cmake")

add_executable(agent_memory_mdbx_installed_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../common/mdbx_consumer.cpp")
target_link_libraries(agent_memory_mdbx_installed_consumer
    PRIVATE agent_memory::agent_memory)
target_compile_features(agent_memory_mdbx_installed_consumer PRIVATE cxx_std_17)

add_executable(agent_memory_conversation_durable_installed_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../examples/conversation_durable.cpp")
target_link_libraries(agent_memory_conversation_durable_installed_consumer PRIVATE
    agent_memory::agent_memory mdbx_containers::mdbx_containers)
set_target_properties(agent_memory_conversation_durable_installed_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

add_executable(agent_memory_conversation_episode_installed_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../tests/infrastructure/mdbx/mdbx_conversation_episode_memory_test.cpp")
target_link_libraries(agent_memory_conversation_episode_installed_consumer PRIVATE
    agent_memory::agent_memory mdbx_containers::mdbx_containers)
set_target_properties(agent_memory_conversation_episode_installed_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

add_executable(agent_memory_runtime_episode_installed_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../tests/infrastructure/mdbx/mdbx_runtime_episode_memory_test.cpp")
target_link_libraries(agent_memory_runtime_episode_installed_consumer PRIVATE
    agent_memory::agent_memory mdbx_containers::mdbx_containers)
set_target_properties(agent_memory_runtime_episode_installed_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

add_executable(agent_memory_documents_installed_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../examples/managed_documents.cpp")
target_link_libraries(agent_memory_documents_installed_consumer PRIVATE
    agent_memory::agent_memory mdbx_containers::mdbx_containers)
set_target_properties(agent_memory_documents_installed_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
if(MINGW)
    target_link_options(agent_memory_documents_installed_consumer PRIVATE -municode)
endif()

add_executable(agent_memory_episode_destination_copy_installed_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../tests/infrastructure/mdbx/episode_destination_copy_test.cpp")
target_link_libraries(agent_memory_episode_destination_copy_installed_consumer PRIVATE
    agent_memory::agent_memory mdbx_containers::mdbx_containers)
set_target_properties(agent_memory_episode_destination_copy_installed_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
if(MINGW)
    target_link_options(agent_memory_episode_destination_copy_installed_consumer PRIVATE -static-libstdc++ -static-libgcc)
endif()

add_executable(agent_memory_episode_host_installed_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../tests/infrastructure/mdbx/episode_host_serialization_test.cpp")
target_link_libraries(agent_memory_episode_host_installed_consumer PRIVATE
    agent_memory::agent_memory mdbx_containers::mdbx_containers)
set_target_properties(agent_memory_episode_host_installed_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

add_executable(agent_memory_exact_semantic_installed_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../common/exact_semantic_consumer.cpp")
target_link_libraries(agent_memory_exact_semantic_installed_consumer
    PRIVATE agent_memory::agent_memory)
target_compile_features(agent_memory_exact_semantic_installed_consumer PRIVATE cxx_std_17)
set_target_properties(agent_memory_exact_semantic_installed_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

add_executable(agent_memory_mdbx_durable_record_installed_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../common/mdbx_durable_record_consumer.cpp")
target_link_libraries(agent_memory_mdbx_durable_record_installed_consumer
    PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers)
set_target_properties(agent_memory_mdbx_durable_record_installed_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
