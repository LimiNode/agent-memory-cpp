cmake_minimum_required(VERSION 3.20)
project(agent_memory_installed_consumer LANGUAGES CXX)

find_package(agent_memory CONFIG REQUIRED)
include("${CMAKE_CURRENT_LIST_DIR}/../common/verify_public_header_manifest.cmake")

string(REPLACE "." ";" _agent_memory_version_parts "${agent_memory_PACKAGE_VERSION}")
list(LENGTH _agent_memory_version_parts _agent_memory_version_count)
if(NOT _agent_memory_version_count EQUAL 3)
    message(FATAL_ERROR "Unexpected agent_memory_PACKAGE_VERSION: ${agent_memory_PACKAGE_VERSION}")
endif()
list(GET _agent_memory_version_parts 0 _agent_memory_version_major)
list(GET _agent_memory_version_parts 1 _agent_memory_version_minor)
list(GET _agent_memory_version_parts 2 _agent_memory_version_patch)

add_executable(agent_memory_installed_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../common/library_info_consumer.cpp")
target_link_libraries(agent_memory_installed_consumer
    PRIVATE agent_memory::agent_memory)
target_compile_features(agent_memory_installed_consumer PRIVATE cxx_std_17)
add_executable(agent_memory_external_identity_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../examples/external_identity.cpp")
target_link_libraries(agent_memory_external_identity_consumer PRIVATE agent_memory::agent_memory)
set_target_properties(agent_memory_external_identity_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

add_executable(agent_memory_conversation_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../examples/conversation.cpp")
target_link_libraries(agent_memory_conversation_consumer PRIVATE agent_memory::agent_memory)
set_target_properties(agent_memory_conversation_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

target_compile_definitions(agent_memory_installed_consumer PRIVATE
    AGENT_MEMORY_EXPECTED_VERSION_MAJOR=${_agent_memory_version_major}
    AGENT_MEMORY_EXPECTED_VERSION_MINOR=${_agent_memory_version_minor}
    AGENT_MEMORY_EXPECTED_VERSION_PATCH=${_agent_memory_version_patch})

add_executable(agent_memory_conversation_codec_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../examples/conversation_codec.cpp")
target_link_libraries(agent_memory_conversation_codec_consumer PRIVATE agent_memory::agent_memory)
set_target_properties(agent_memory_conversation_codec_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

add_executable(agent_memory_conversation_store_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../examples/conversation_store.cpp")
target_link_libraries(agent_memory_conversation_store_consumer PRIVATE agent_memory::agent_memory)
set_target_properties(agent_memory_conversation_store_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

add_executable(agent_memory_durable_record_memory_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../examples/durable_record_memory.cpp")
target_link_libraries(agent_memory_durable_record_memory_consumer PRIVATE agent_memory::agent_memory)
set_target_properties(agent_memory_durable_record_memory_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

add_executable(agent_memory_revision_memory_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../common/revision_consumer.cpp")
target_link_libraries(agent_memory_revision_memory_consumer PRIVATE agent_memory::agent_memory)
set_target_properties(agent_memory_revision_memory_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

add_executable(agent_memory_conversation_import_consumer
    "${CMAKE_CURRENT_LIST_DIR}/../../../examples/conversation_import.cpp")
target_link_libraries(agent_memory_conversation_import_consumer PRIVATE agent_memory::agent_memory)
set_target_properties(agent_memory_conversation_import_consumer PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
