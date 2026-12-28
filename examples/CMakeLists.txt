add_executable(agent_memory_basic_usage
    basic_usage.cpp
)

add_executable(agent_memory_external_identity external_identity.cpp)
target_link_libraries(agent_memory_external_identity PRIVATE agent_memory::agent_memory)

add_executable(agent_memory_conversation conversation.cpp)
target_link_libraries(agent_memory_conversation PRIVATE agent_memory::agent_memory)
add_executable(agent_memory_conversation_codec conversation_codec.cpp)
target_link_libraries(agent_memory_conversation_codec PRIVATE agent_memory::agent_memory)
set_target_properties(agent_memory_conversation_codec PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
add_executable(agent_memory_conversation_store conversation_store.cpp)
target_link_libraries(agent_memory_conversation_store PRIVATE agent_memory::agent_memory)
set_target_properties(agent_memory_conversation_store PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

add_executable(agent_memory_durable_record_memory durable_record_memory.cpp)
target_link_libraries(agent_memory_durable_record_memory PRIVATE agent_memory::agent_memory)

add_executable(agent_memory_conversation_import conversation_import.cpp)
target_link_libraries(agent_memory_conversation_import PRIVATE agent_memory::agent_memory)
set_target_properties(agent_memory_conversation_import PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
set_target_properties(agent_memory_conversation PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)

target_link_libraries(agent_memory_basic_usage
    PRIVATE
        agent_memory::agent_memory
)

add_executable(agent_memory_canonical_content
    canonical_content.cpp
)

target_link_libraries(agent_memory_canonical_content
    PRIVATE
        agent_memory::agent_memory
)

add_executable(agent_memory_prompt_composition
    prompt_composition.cpp
)

target_link_libraries(agent_memory_prompt_composition
    PRIVATE
        agent_memory::agent_memory
)

add_executable(agent_memory_managed_memory
    managed_memory.cpp
)
target_link_libraries(agent_memory_managed_memory
    PRIVATE
        agent_memory::agent_memory
)

add_executable(agent_memory_multi_agent_memory
    multi_agent_memory.cpp
)
target_link_libraries(agent_memory_multi_agent_memory
    PRIVATE
        agent_memory::agent_memory
)

if(AGENT_MEMORY_ENABLE_MDBX)
    add_executable(agent_memory_managed_memory_board managed_memory_board.cpp)
    target_link_libraries(agent_memory_managed_memory_board PRIVATE
        agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    if(MINGW)
        target_link_options(agent_memory_managed_memory_board PRIVATE -municode)
    endif()

    add_executable(agent_memory_conversation_durable conversation_durable.cpp)
    target_link_libraries(agent_memory_conversation_durable PRIVATE
        agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})

    add_executable(agent_memory_durable_lexical_document_memory
        durable_lexical_document_memory.cpp
    )

    target_link_libraries(agent_memory_durable_lexical_document_memory
        PRIVATE
            agent_memory::agent_memory
    )

    add_executable(agent_memory_resource_importer
        resource_importer.cpp
    )

    target_link_libraries(agent_memory_resource_importer
        PRIVATE
            agent_memory::agent_memory
    )
endif()
