add_executable(agent_memory_smoke
    smoke/agent_memory_smoke.cpp
)

target_link_libraries(agent_memory_smoke
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_smoke COMMAND agent_memory_smoke)

add_executable(agent_memory_sha256_test domain/sha256_test.cpp)
target_link_libraries(agent_memory_sha256_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_sha256_test COMMAND agent_memory_sha256_test)

add_executable(agent_memory_conversation_durable_codec_test
    storage/conversation_durable_codec_test.cpp)
target_link_libraries(agent_memory_conversation_durable_codec_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_conversation_durable_codec_test COMMAND agent_memory_conversation_durable_codec_test)

file(GLOB_RECURSE agent_memory_public_headers
    CONFIGURE_DEPENDS
    RELATIVE ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/src/*.hpp
)
list(SORT agent_memory_public_headers)
list(REMOVE_ITEM agent_memory_public_headers
    "agent_memory/index/SharedInt8ScoringInternal.hpp"
    "agent_memory/index/PackedLsq32ScorerInternal.hpp"
    "agent_memory/index/Thq4IntervalAdcInternal.hpp"
    "agent_memory/ingestion/ConversationSourceImporterInternal.hpp"
    "agent_memory/infrastructure/mdbx/MdbxPopulationInternal.hpp"
    "agent_memory/storage/ConversationStoreInternal.hpp"
    "agent_memory/infrastructure/mdbx/ConversationDurableCodecInternal.hpp"
    "agent_memory/infrastructure/mdbx/ConversationReadDiagnosticsInternal.hpp"
    "agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.hpp"
    "agent_memory/infrastructure/mdbx/MdbxBoundedDestinationReadInternal.hpp"
    "agent_memory/infrastructure/mdbx/MdbxEpisodeDestinationInternal.hpp"
    "agent_memory/domain/ExternalObjectRefEncodingInternal.hpp"
    "agent_memory/index/ExactCosineScoringInternal.hpp"
    "agent_memory/index/ExactNumericalPrimitivesInternal.hpp"
    "agent_memory/index/PackedTq1Pq8ScorerInternal.hpp"
    "agent_memory/index/PackedLsq32ScorerInternal.hpp"
)

# These public headers intentionally reject JSON-disabled translation units.
# Keep the generic self-sufficiency target focused on headers available in the
# selected configuration; the JSON-enabled configuration still compiles them.
if(NOT AGENT_MEMORY_ENABLE_JSON)
    list(REMOVE_ITEM agent_memory_public_headers
        "agent_memory/eval/AutoencoderBinaryArtifact.hpp"
        "agent_memory/eval/DatasetLoader.hpp"
        "agent_memory/eval/PrecomputedEmbeddingDataset.hpp"
    )
endif()

set(agent_memory_header_self_sufficiency_sources)
set(agent_memory_header_self_sufficiency_dir
    ${CMAKE_CURRENT_BINARY_DIR}/header_self_sufficiency
)
file(MAKE_DIRECTORY ${agent_memory_header_self_sufficiency_dir})

foreach(agent_memory_public_header IN LISTS agent_memory_public_headers)
    string(MAKE_C_IDENTIFIER
        "${agent_memory_public_header}"
        agent_memory_header_source_name
    )
    set(agent_memory_header_source
        "${agent_memory_header_self_sufficiency_dir}/${agent_memory_header_source_name}.cpp"
    )
    file(WRITE
        "${agent_memory_header_source}"
        "#include <${agent_memory_public_header}>\n\n"
        "void ${agent_memory_header_source_name}_is_self_sufficient() {}\n"
    )
    list(APPEND agent_memory_header_self_sufficiency_sources
        "${agent_memory_header_source}"
    )
endforeach()

set(agent_memory_header_self_sufficiency_main
    "${agent_memory_header_self_sufficiency_dir}/main.cpp"
)
file(WRITE
    "${agent_memory_header_self_sufficiency_main}"
    "int main() { return 0; }\n"
)

add_executable(agent_memory_header_self_sufficiency_test
    ${agent_memory_header_self_sufficiency_main}
    ${agent_memory_header_self_sufficiency_sources}
)

target_link_libraries(agent_memory_header_self_sufficiency_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_header_self_sufficiency_test
    COMMAND agent_memory_header_self_sufficiency_test
)

add_executable(agent_memory_domain_primitives_test
    domain/domain_primitives_test.cpp
)

target_link_libraries(agent_memory_domain_primitives_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_domain_primitives_test COMMAND agent_memory_domain_primitives_test)

add_executable(agent_memory_artifact_identity_test
    domain/artifact_identity_test.cpp
)

target_link_libraries(agent_memory_artifact_identity_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_artifact_identity_test COMMAND agent_memory_artifact_identity_test)

add_executable(agent_memory_external_object_ref_test domain/external_object_ref_test.cpp)
target_link_libraries(agent_memory_external_object_ref_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_external_object_ref_test COMMAND agent_memory_external_object_ref_test)

add_executable(agent_memory_external_identity_copy_failure_test domain/external_identity_copy_failure_test.cpp)
target_link_libraries(agent_memory_external_identity_copy_failure_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_external_identity_copy_failure_test COMMAND agent_memory_external_identity_copy_failure_test)
set_tests_properties(agent_memory_external_identity_copy_failure_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

add_executable(agent_memory_conversation_test domain/conversation_test.cpp)
target_link_libraries(agent_memory_conversation_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_conversation_test COMMAND agent_memory_conversation_test)
set_tests_properties(agent_memory_conversation_test PROPERTIES TIMEOUT 30)

add_executable(agent_memory_conversation_codec_test domain/conversation_codec_test.cpp)
target_link_libraries(agent_memory_conversation_codec_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_conversation_codec_test COMMAND agent_memory_conversation_codec_test)
set_tests_properties(agent_memory_conversation_codec_test PROPERTIES TIMEOUT 120)

add_executable(agent_memory_conversation_store_test storage/conversation_store_test.cpp)
target_link_libraries(agent_memory_conversation_store_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_conversation_store_test COMMAND agent_memory_conversation_store_test)
set_tests_properties(agent_memory_conversation_store_test PROPERTIES TIMEOUT 60)

find_package(Threads REQUIRED)
add_executable(agent_memory_durable_record_store_test storage/durable_record_store_test.cpp)
target_link_libraries(agent_memory_durable_record_store_test PRIVATE agent_memory::agent_memory Threads::Threads)
add_test(NAME agent_memory_durable_record_store_test COMMAND agent_memory_durable_record_store_test)
set_tests_properties(agent_memory_durable_record_store_test PROPERTIES TIMEOUT 30)

add_executable(agent_memory_exact_source_publication_fixture storage/exact_source_publication_fixture.cpp)
target_link_libraries(agent_memory_exact_source_publication_fixture PRIVATE agent_memory::agent_memory)
if(TARGET mdbx_containers::mdbx_containers)
    target_link_libraries(agent_memory_exact_source_publication_fixture PRIVATE mdbx_containers::mdbx_containers)
endif()
add_test(NAME agent_memory_exact_source_publication_fixture COMMAND agent_memory_exact_source_publication_fixture)
set_tests_properties(agent_memory_exact_source_publication_fixture PROPERTIES TIMEOUT 30)

add_executable(agent_memory_conversation_store_revision_test storage/conversation_store_revision_test.cpp)
target_link_libraries(agent_memory_conversation_store_revision_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_conversation_store_revision_test COMMAND agent_memory_conversation_store_revision_test)

add_executable(agent_memory_conversation_store_failure_test storage/conversation_store_failure_test.cpp)
target_link_libraries(agent_memory_conversation_store_failure_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_conversation_store_failure_test COMMAND agent_memory_conversation_store_failure_test)
set_tests_properties(agent_memory_conversation_store_failure_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

add_test(NAME agent_memory_conversation_store_external_failure_test
    COMMAND agent_memory_conversation_store_failure_test external)
set_tests_properties(agent_memory_conversation_store_external_failure_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

add_executable(agent_memory_canonical_content_test
    domain/canonical_content_test.cpp
)

target_link_libraries(agent_memory_canonical_content_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_canonical_content_test COMMAND agent_memory_canonical_content_test)

add_executable(agent_memory_canonical_navigation_test
    domain/canonical_navigation_test.cpp
)
target_link_libraries(agent_memory_canonical_navigation_test
    PRIVATE agent_memory::agent_memory
)
add_test(NAME agent_memory_canonical_navigation_test COMMAND agent_memory_canonical_navigation_test)

add_executable(agent_memory_canonical_navigation_store_test
    storage/canonical_navigation_store_test.cpp
)
target_link_libraries(agent_memory_canonical_navigation_store_test
    PRIVATE agent_memory::agent_memory
)
add_test(NAME agent_memory_canonical_navigation_store_test
    COMMAND agent_memory_canonical_navigation_store_test
)

add_executable(agent_memory_prompt_composition_test
    domain/prompt_composition_test.cpp
)
target_link_libraries(agent_memory_prompt_composition_test
    PRIVATE agent_memory::agent_memory
)
add_test(NAME agent_memory_prompt_composition_test COMMAND agent_memory_prompt_composition_test)

add_executable(agent_memory_file_raw_blob_store_test
    storage/file_raw_blob_store_test.cpp
)

target_link_libraries(agent_memory_file_raw_blob_store_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_file_raw_blob_store_test COMMAND agent_memory_file_raw_blob_store_test)

add_executable(agent_memory_canonical_flat_storage_test
    storage/canonical_flat_storage_test.cpp
)

target_link_libraries(agent_memory_canonical_flat_storage_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_canonical_flat_storage_test COMMAND agent_memory_canonical_flat_storage_test)

add_executable(agent_memory_knowledge_unit_test
    domain/knowledge_unit_test.cpp
)

target_link_libraries(agent_memory_knowledge_unit_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_knowledge_unit_test COMMAND agent_memory_knowledge_unit_test)

add_executable(agent_memory_search_projection_test
    domain/search_projection_test.cpp
)
target_link_libraries(agent_memory_search_projection_test
    PRIVATE
        agent_memory::agent_memory
)
add_test(NAME agent_memory_search_projection_test COMMAND agent_memory_search_projection_test)

add_executable(agent_memory_resource_manifest_test
    domain/resource_manifest_test.cpp
)

target_link_libraries(agent_memory_resource_manifest_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_resource_manifest_test COMMAND agent_memory_resource_manifest_test)

add_executable(agent_memory_embedding_contracts_test
    embedding/embedding_contracts_test.cpp
)

target_link_libraries(agent_memory_embedding_contracts_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_embedding_contracts_test COMMAND agent_memory_embedding_contracts_test)

add_executable(agent_memory_evaluation_contracts_test
    eval/evaluation_contracts_test.cpp
)

target_link_libraries(agent_memory_evaluation_contracts_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_evaluation_contracts_test COMMAND agent_memory_evaluation_contracts_test)

add_executable(agent_memory_eval_runner_test
    eval/runner_test.cpp
)

target_link_libraries(agent_memory_eval_runner_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_eval_runner_test COMMAND agent_memory_eval_runner_test)

add_executable(agent_memory_benchmark_report_test
    eval/benchmark_report_test.cpp
)

target_link_libraries(agent_memory_benchmark_report_test
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

add_test(NAME agent_memory_benchmark_report_test COMMAND agent_memory_benchmark_report_test)

add_executable(agent_memory_retriever_adapter_test
    eval/retriever_adapter_test.cpp
)

target_link_libraries(agent_memory_retriever_adapter_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_retriever_adapter_test COMMAND agent_memory_retriever_adapter_test)

if(AGENT_MEMORY_ENABLE_JSON)
    add_executable(agent_memory_autoencoder_binary_artifact_test
        eval/autoencoder_binary_artifact_test.cpp
    )

    target_link_libraries(agent_memory_autoencoder_binary_artifact_test
        PRIVATE
            agent_memory::agent_memory
            agent_memory::json
    )

    add_test(
        NAME agent_memory_autoencoder_binary_artifact_test
        COMMAND agent_memory_autoencoder_binary_artifact_test
    )

    add_executable(agent_memory_dataset_loader_test
        eval/loader_test.cpp
    )

    target_link_libraries(agent_memory_dataset_loader_test
        PRIVATE
            agent_memory::agent_memory
            agent_memory::json
    )

    target_include_directories(agent_memory_dataset_loader_test
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/eval/fixtures
    )

    add_test(
        NAME agent_memory_dataset_loader_test
        COMMAND agent_memory_dataset_loader_test
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/eval
    )

    add_executable(agent_memory_precomputed_embedding_dataset_loader_test
        eval/precomputed_embedding_dataset_loader_test.cpp
    )

    target_link_libraries(agent_memory_precomputed_embedding_dataset_loader_test
        PRIVATE
            agent_memory::agent_memory
            agent_memory::json
    )

    add_test(
        NAME agent_memory_precomputed_embedding_dataset_loader_test
        COMMAND agent_memory_precomputed_embedding_dataset_loader_test
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/eval
    )

    add_executable(agent_memory_synthetic_sweep_test
        eval/synthetic_sweep_test.cpp
    )

    target_link_libraries(agent_memory_synthetic_sweep_test
        PRIVATE
            agent_memory::agent_memory
            agent_memory::json
    )

    target_include_directories(agent_memory_synthetic_sweep_test
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/eval/fixtures
    )

    add_test(
        NAME agent_memory_synthetic_sweep_test
        COMMAND agent_memory_synthetic_sweep_test
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/eval
    )
endif()

add_executable(agent_memory_vector_index_contracts_test
    index/vector_index_contracts_test.cpp
)

target_link_libraries(agent_memory_vector_index_contracts_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_vector_index_contracts_test COMMAND agent_memory_vector_index_contracts_test)

add_executable(agent_memory_vector_similarity_computer_test
    index/vector_similarity_computer_test.cpp
)

target_link_libraries(agent_memory_vector_similarity_computer_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_vector_similarity_computer_test
    COMMAND agent_memory_vector_similarity_computer_test
)

add_executable(agent_memory_packed_lsq32_scorer_test index/packed_lsq32_scorer_test.cpp)
target_link_libraries(agent_memory_packed_lsq32_scorer_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_packed_lsq32_scorer_test COMMAND agent_memory_packed_lsq32_scorer_test)

# Local bounded replay; neither external data nor the reference runner is needed by CTest.
add_executable(agent_memory_packed_lsq32_replay EXCLUDE_FROM_ALL index/packed_lsq32_replay.cpp)
target_link_libraries(agent_memory_packed_lsq32_replay PRIVATE agent_memory::agent_memory)
add_executable(agent_memory_packed_lsq32_native_control EXCLUDE_FROM_ALL index/packed_lsq32_replay.cpp)
target_compile_definitions(agent_memory_packed_lsq32_native_control PRIVATE AGENT_MEMORY_LSQ32_NATIVE_CONTROL=1)

add_executable(agent_memory_binary_signature_test
    index/binary_signature_test.cpp
)

target_link_libraries(agent_memory_binary_signature_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_binary_signature_test COMMAND agent_memory_binary_signature_test)

add_executable(agent_memory_asymmetric_binary_signature_scorer_test
    index/asymmetric_binary_signature_scorer_test.cpp
)

target_link_libraries(agent_memory_asymmetric_binary_signature_scorer_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_asymmetric_binary_signature_scorer_test
    COMMAND agent_memory_asymmetric_binary_signature_scorer_test
)

add_executable(agent_memory_packed_tq1_pq8_scorer_test
    index/packed_tq1_pq8_scorer_test.cpp
)
target_link_libraries(agent_memory_packed_tq1_pq8_scorer_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_packed_tq1_pq8_scorer_test COMMAND agent_memory_packed_tq1_pq8_scorer_test)

# Explicit local replay tool; no external research data is required by CTest.
add_executable(agent_memory_packed_tq1_pq8_replay index/packed_tq1_pq8_replay.cpp)
target_link_libraries(agent_memory_packed_tq1_pq8_replay PRIVATE agent_memory::agent_memory)

add_executable(agent_memory_aggregate_binary_signature_test
    index/aggregate_binary_signature_test.cpp
)

target_link_libraries(agent_memory_aggregate_binary_signature_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_aggregate_binary_signature_test
    COMMAND agent_memory_aggregate_binary_signature_test
)

add_executable(agent_memory_flat_binary_signature_index_test
    index/flat_binary_signature_index_test.cpp
)

target_link_libraries(agent_memory_flat_binary_signature_index_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_flat_binary_signature_index_test
    COMMAND agent_memory_flat_binary_signature_index_test
)

add_executable(agent_memory_multi_probe_hamming_index_test
    index/multi_probe_hamming_index_test.cpp
)

target_link_libraries(agent_memory_multi_probe_hamming_index_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_multi_probe_hamming_index_test
    COMMAND agent_memory_multi_probe_hamming_index_test
)

add_executable(agent_memory_binary_signature_encoder_test
    index/binary_signature_encoder_test.cpp
)

target_link_libraries(agent_memory_binary_signature_encoder_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_binary_signature_encoder_test COMMAND agent_memory_binary_signature_encoder_test)

add_executable(agent_memory_binary_signature_encoder_registry_test
    index/binary_signature_encoder_registry_test.cpp
)

target_link_libraries(agent_memory_binary_signature_encoder_registry_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_binary_signature_encoder_registry_test
    COMMAND agent_memory_binary_signature_encoder_registry_test
)

add_executable(agent_memory_exact_vector_index_test
    index/exact_vector_index_test.cpp
)

target_link_libraries(agent_memory_exact_vector_index_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_exact_vector_index_test COMMAND agent_memory_exact_vector_index_test)

if(AGENT_MEMORY_BUILD_RESEARCH_TESTS)
    add_executable(agent_memory_explicit_cosine_scorer_control
        index/explicit_cosine_scorer_control.cpp
        ${PROJECT_SOURCE_DIR}/src/agent_memory/index/ExactCosineScoringInternal.cpp)
    target_link_libraries(agent_memory_explicit_cosine_scorer_control PRIVATE agent_memory::agent_memory)
    if(MSVC)
        target_compile_options(agent_memory_explicit_cosine_scorer_control PRIVATE /W4 /fp:strict)
    else()
        target_compile_options(agent_memory_explicit_cosine_scorer_control PRIVATE
            -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off)
    endif()
    add_test(NAME agent_memory_explicit_cosine_scorer_oracle
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/index/explicit_cosine_scorer_oracle.py"
            "$<TARGET_FILE:agent_memory_explicit_cosine_scorer_control>")
    add_executable(agent_memory_shared_int8_scoring_test index/shared_int8_scoring_test.cpp)
    target_link_libraries(agent_memory_shared_int8_scoring_test PRIVATE agent_memory::agent_memory)
    add_test(NAME agent_memory_shared_int8_scoring_test COMMAND agent_memory_shared_int8_scoring_test)
    add_executable(agent_memory_thq4_interval_adc_test index/thq4_interval_adc_test.cpp)
    target_link_libraries(agent_memory_thq4_interval_adc_test PRIVATE agent_memory::agent_memory)
    add_test(NAME agent_memory_thq4_interval_adc_test COMMAND agent_memory_thq4_interval_adc_test)
endif()

add_executable(agent_memory_retrieval_contracts_test
    retrieval/retrieval_contracts_test.cpp
)

target_link_libraries(agent_memory_retrieval_contracts_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_retrieval_contracts_test COMMAND agent_memory_retrieval_contracts_test)

add_executable(agent_memory_hybrid_reranker_admission_test
    retrieval/hybrid_reranker_admission_test.cpp
)

target_link_libraries(agent_memory_hybrid_reranker_admission_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_hybrid_reranker_admission_test
    COMMAND agent_memory_hybrid_reranker_admission_test
)

if(AGENT_MEMORY_ENABLE_JSON)
    add_executable(agent_memory_exact_vector_retriever_test
        retrieval/exact_vector_retriever_test.cpp
    )

    target_link_libraries(agent_memory_exact_vector_retriever_test
        PRIVATE
            agent_memory::agent_memory
            agent_memory::json
    )

    target_include_directories(agent_memory_exact_vector_retriever_test
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/eval/fixtures
    )

    add_test(
        NAME agent_memory_exact_vector_retriever_test
        COMMAND agent_memory_exact_vector_retriever_test
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/retrieval
    )
endif()

add_executable(agent_memory_exact_lexical_retriever_test
    retrieval/exact_lexical_retriever_test.cpp
)

target_link_libraries(agent_memory_exact_lexical_retriever_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_exact_lexical_retriever_test
    COMMAND agent_memory_exact_lexical_retriever_test
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/retrieval
)

add_executable(agent_memory_projection_aware_lexical_retriever_test
    retrieval/projection_aware_lexical_retriever_test.cpp
)

target_link_libraries(agent_memory_projection_aware_lexical_retriever_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_projection_aware_lexical_retriever_test
    COMMAND agent_memory_projection_aware_lexical_retriever_test
)

add_executable(agent_memory_revision_bound_retrieval_test
    retrieval/revision_bound_retrieval_test.cpp
)

target_link_libraries(agent_memory_revision_bound_retrieval_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_revision_bound_retrieval_test
    COMMAND agent_memory_revision_bound_retrieval_test
)

add_executable(agent_memory_resource_indexer_test
    ingestion/resource_indexer_test.cpp
)

target_link_libraries(agent_memory_resource_indexer_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_resource_indexer_test COMMAND agent_memory_resource_indexer_test)

add_executable(agent_memory_structural_segment_set_test
    ingestion/structural_segment_set_test.cpp
)
target_link_libraries(agent_memory_structural_segment_set_test
    PRIVATE agent_memory::agent_memory
)
add_test(NAME agent_memory_structural_segment_set_test
    COMMAND agent_memory_structural_segment_set_test
)

if(AGENT_MEMORY_ENABLE_ZSTD)
    add_executable(agent_memory_framed_zstd_codec_test
        storage/framed_zstd_codec_test.cpp
    )
    target_link_libraries(agent_memory_framed_zstd_codec_test
        PRIVATE agent_memory::agent_memory
    )
    add_test(NAME agent_memory_framed_zstd_codec_test
        COMMAND agent_memory_framed_zstd_codec_test
    )
endif()

add_executable(agent_memory_typed_representation_locator_test
    domain/typed_representation_locator_test.cpp
)
target_link_libraries(agent_memory_typed_representation_locator_test
    PRIVATE agent_memory::agent_memory
)
add_test(NAME agent_memory_typed_representation_locator_test
    COMMAND agent_memory_typed_representation_locator_test
)

add_executable(agent_memory_tokenizer_contracts_test
    lexical/tokenizer_contracts_test.cpp
)

target_link_libraries(agent_memory_tokenizer_contracts_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_tokenizer_contracts_test COMMAND agent_memory_tokenizer_contracts_test)

add_executable(agent_memory_standard_tokenizer_test
    lexical/standard_tokenizer_test.cpp
)

target_link_libraries(agent_memory_standard_tokenizer_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_standard_tokenizer_test COMMAND agent_memory_standard_tokenizer_test)

add_executable(agent_memory_lexical_parity_export
    ../tools/lexical-research/cpp_lexical_parity_export.cpp
)

target_link_libraries(agent_memory_lexical_parity_export
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_lexical_parity_export_smoke
    COMMAND agent_memory_lexical_parity_export
)

if(AGENT_MEMORY_BUILD_RESEARCH_TESTS)
    add_test(
        NAME agent_memory_cpp_lexical_parity_self_test
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/../tools/lexical-research/run_cpp_lexical_parity.py
                --cpp-exporter $<TARGET_FILE:agent_memory_lexical_parity_export>
                --golden ${CMAKE_CURRENT_SOURCE_DIR}/../tools/lexical-research/fixtures/cpp_tokenizer_golden.json
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/..
    )

    add_test(
        NAME agent_memory_cpp_lexical_parity_mutation_self_test
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/../tools/lexical-research/run_cpp_lexical_parity.py
                --cpp-exporter $<TARGET_FILE:agent_memory_lexical_parity_export>
                --golden ${CMAKE_CURRENT_SOURCE_DIR}/../tools/lexical-research/fixtures/cpp_tokenizer_golden.json
                --mutation-self-test-only
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/..
    )
endif()

add_executable(agent_memory_lexical_value_types_test
    lexical/lexical_value_types_test.cpp
)

target_link_libraries(agent_memory_lexical_value_types_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_lexical_value_types_test COMMAND agent_memory_lexical_value_types_test)

add_executable(agent_memory_persistent_lexical_index_contract_test
    lexical/persistent_lexical_index_contract_test.cpp
)

target_link_libraries(agent_memory_persistent_lexical_index_contract_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_persistent_lexical_index_contract_test
    COMMAND agent_memory_persistent_lexical_index_contract_test
)

add_executable(agent_memory_flat_lexical_index_test
    lexical/flat_lexical_index_test.cpp
)

target_link_libraries(agent_memory_flat_lexical_index_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(NAME agent_memory_flat_lexical_index_test COMMAND agent_memory_flat_lexical_index_test)

add_executable(agent_memory_lexical_segment_encoding_test
    lexical/lexical_segment_encoding_test.cpp
)

target_link_libraries(agent_memory_lexical_segment_encoding_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_lexical_segment_encoding_test
    COMMAND agent_memory_lexical_segment_encoding_test
)

add_executable(agent_memory_token_dictionary_contract_test
    lexical/token_dictionary_contract_test.cpp
)

target_link_libraries(agent_memory_token_dictionary_contract_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_token_dictionary_contract_test
    COMMAND agent_memory_token_dictionary_contract_test
)

add_executable(agent_memory_lexical_index_contract_test
    lexical/lexical_index_contract_test.cpp
)

target_link_libraries(agent_memory_lexical_index_contract_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_lexical_index_contract_test
    COMMAND agent_memory_lexical_index_contract_test
)

add_executable(agent_memory_exact_lexical_index_test
    lexical/exact_lexical_index_test.cpp
)

target_link_libraries(agent_memory_exact_lexical_index_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_exact_lexical_index_test
    COMMAND agent_memory_exact_lexical_index_test
)

add_executable(agent_memory_keyword_overlap_index_test
    lexical/keyword_overlap_index_test.cpp
)

target_link_libraries(agent_memory_keyword_overlap_index_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_keyword_overlap_index_test
    COMMAND agent_memory_keyword_overlap_index_test
)

add_executable(agent_memory_scaffolding_test
    lexical/scaffolding_test.cpp
)

target_link_libraries(agent_memory_scaffolding_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_scaffolding_test
    COMMAND agent_memory_scaffolding_test
)

add_executable(agent_memory_document_storage_contract_test
    storage/document_storage_contract_test.cpp
)

target_link_libraries(agent_memory_document_storage_contract_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_document_storage_contract_test
    COMMAND agent_memory_document_storage_contract_test
)

add_executable(agent_memory_storage_identity_mapping_test
    storage/storage_identity_mapping_test.cpp
)

target_link_libraries(agent_memory_storage_identity_mapping_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_storage_identity_mapping_test
    COMMAND agent_memory_storage_identity_mapping_test
)

add_executable(agent_memory_resource_manifest_storage_contract_test
    storage/resource_manifest_storage_contract_test.cpp
)

target_link_libraries(agent_memory_resource_manifest_storage_contract_test
    PRIVATE
        agent_memory::agent_memory
)

add_test(
    NAME agent_memory_resource_manifest_storage_contract_test
    COMMAND agent_memory_resource_manifest_storage_contract_test
)

add_executable(agent_memory_feature_flags_test
    storage/feature_flags_test.cpp
)

target_link_libraries(agent_memory_feature_flags_test
    PRIVATE
        agent_memory::agent_memory
)

target_compile_definitions(agent_memory_feature_flags_test
    PRIVATE
        AGENT_MEMORY_EXPECTED_HAS_MDBX=$<BOOL:${AGENT_MEMORY_ENABLE_MDBX}>
)

add_test(NAME agent_memory_feature_flags_test COMMAND agent_memory_feature_flags_test)

if(AGENT_MEMORY_ENABLE_MDBX)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    if(AGENT_MEMORY_EXPERIMENTAL_MDBX_POPULATION)
        add_executable(agent_memory_mdbx_population_test
            infrastructure/mdbx/mdbx_population_test.cpp)
        target_link_libraries(agent_memory_mdbx_population_test
            PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
        if(AGENT_MEMORY_BUILD_RESEARCH_TESTS)
            # Pull the instrumented definitions into this executable only.
            # The normal archive, its tests and the installed API are unchanged.
            set(population_dir "${PROJECT_SOURCE_DIR}/src/agent_memory/infrastructure/mdbx")
            set(population_generator "${PROJECT_SOURCE_DIR}/tools/compact-cascade-qualification/make_population_rollback.py")
            set(population_copy "${CMAKE_CURRENT_BINARY_DIR}/population_faults.cpp")
            add_custom_command(OUTPUT "${population_copy}"
                COMMAND ${Python3_EXECUTABLE} -B "${population_generator}"
                    "${population_dir}/MdbxPopulationInternal.cpp" "${population_copy}"
                DEPENDS "${population_generator}" "${population_dir}/MdbxPopulationInternal.cpp"
                VERBATIM)
            add_executable(agent_memory_population_rollback EXCLUDE_FROM_ALL
                infrastructure/mdbx/mdbx_population_test.cpp "${population_copy}")
            target_include_directories(agent_memory_population_rollback PRIVATE "${population_dir}")
            target_compile_definitions(agent_memory_population_rollback PRIVATE AGENT_MEMORY_TEST_POPULATION_FAULTS=1)
            target_link_libraries(agent_memory_population_rollback
                PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
        endif()
        # Run the cross-owner refusal only when both private readers are built.
        if(AGENT_MEMORY_EXPERIMENTAL_MDBX_DIRECTORY AND
           EXISTS "${PROJECT_SOURCE_DIR}/src/agent_memory/infrastructure/mdbx/MdbxCompactDirectoryInternal.hpp")
            target_compile_definitions(agent_memory_mdbx_population_test
                PRIVATE AGENT_MEMORY_TEST_COMPACT_DIRECTORY=1)
            # External-data replay only on a joint tree. Link the same archive
            # as the tests; a leftover standalone archive can have a different ABI.
            if(AGENT_MEMORY_BUILD_RESEARCH_TESTS AND TARGET agent_memory_packed_tq1_pq8_scorer_test)
                add_executable(agent_memory_covered_rows_replay EXCLUDE_FROM_ALL
                    ../tools/compact-cascade-qualification/covered_rows.cpp)
                target_link_libraries(agent_memory_covered_rows_replay
                    PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
                if(TARGET agent_memory_bounded_discovery_test)
                    target_compile_definitions(agent_memory_covered_rows_replay
                        PRIVATE AGENT_MEMORY_TEST_BOUNDED_DISCOVERY=1)
                endif()
            endif()
        endif()
        add_test(NAME agent_memory_mdbx_population_test
            COMMAND agent_memory_mdbx_population_test --core)
        add_test(NAME agent_memory_mdbx_population_pressure
            COMMAND agent_memory_mdbx_population_test --pressure)
        add_test(NAME agent_memory_mdbx_population_source
            COMMAND agent_memory_mdbx_population_test --source)
        add_test(NAME agent_memory_mdbx_population_reopen
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/infrastructure/mdbx/check_population_reopen.py
                $<TARGET_FILE:agent_memory_mdbx_population_test>)
        set_tests_properties(
            agent_memory_mdbx_population_test agent_memory_mdbx_population_pressure
            agent_memory_mdbx_population_source agent_memory_mdbx_population_reopen
            PROPERTIES TIMEOUT 420 RESOURCE_LOCK mdbx_population_scratch)
    endif()

    add_executable(agent_memory_mdbx_provider_backup_test
        infrastructure/mdbx/mdbx_provider_backup_test.cpp)
    target_compile_features(agent_memory_mdbx_provider_backup_test PRIVATE cxx_std_17)
    if(MSVC)
        # This provider-only test does not inherit agent_memory's public MSVC settings.
        target_compile_options(agent_memory_mdbx_provider_backup_test PRIVATE /Zc:__cplusplus)
        target_compile_definitions(agent_memory_mdbx_provider_backup_test PRIVATE NOMINMAX)
    endif()
    target_link_libraries(agent_memory_mdbx_provider_backup_test
        PRIVATE ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_mdbx_provider_backup_test
        COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/infrastructure/mdbx/check_mdbx_provider_backup.py
            $<TARGET_FILE:agent_memory_mdbx_provider_backup_test>)
    set_tests_properties(agent_memory_mdbx_provider_backup_test PROPERTIES TIMEOUT 60)

    add_executable(agent_memory_mdbx_durable_record_store_test
        infrastructure/mdbx/mdbx_durable_record_store_test.cpp)
    target_link_libraries(agent_memory_mdbx_durable_record_store_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_mdbx_durable_record_store_test
        COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/infrastructure/mdbx/check_mdbx_durable_record_store.py
            $<TARGET_FILE:agent_memory_mdbx_durable_record_store_test>)
    set_tests_properties(agent_memory_mdbx_durable_record_store_test PROPERTIES TIMEOUT 120)

    add_executable(agent_memory_conversation_current_cache_test
        infrastructure/mdbx/current_cache_test.cpp)
    target_link_libraries(agent_memory_conversation_current_cache_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_conversation_current_cache_test
        COMMAND agent_memory_conversation_current_cache_test)
    set_tests_properties(agent_memory_conversation_current_cache_test PROPERTIES TIMEOUT 180)

    add_executable(agent_memory_conversation_durable_state_qualification_test
        infrastructure/mdbx/conversation_durable_state_qualification_test.cpp)
    target_link_libraries(agent_memory_conversation_durable_state_qualification_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_conversation_durable_state_qualification_test
        COMMAND agent_memory_conversation_durable_state_qualification_test)
    set_tests_properties(agent_memory_conversation_durable_state_qualification_test PROPERTIES TIMEOUT 180)

    add_executable(agent_memory_conversation_durable_current_regression_test
        infrastructure/mdbx/conversation_durable_current_regression_test.cpp)
    target_link_libraries(agent_memory_conversation_durable_current_regression_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_conversation_durable_current_regression_test
        COMMAND agent_memory_conversation_durable_current_regression_test)
    set_tests_properties(agent_memory_conversation_durable_current_regression_test PROPERTIES TIMEOUT 180)

    # The deterministic termination/IPC harness has Windows and Linux implementations.
    if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(agent_memory_conversation_durable_correction_process_test
            infrastructure/mdbx/conversation_durable_correction_process_test.cpp)
        target_link_libraries(agent_memory_conversation_durable_correction_process_test
            PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
        add_test(NAME agent_memory_conversation_durable_correction_process_test
            COMMAND agent_memory_conversation_durable_correction_process_test)
        set_tests_properties(agent_memory_conversation_durable_correction_process_test PROPERTIES TIMEOUT 180)

        add_executable(agent_memory_conversation_durable_process_test
            infrastructure/mdbx/conversation_durable_process_test.cpp)
        target_link_libraries(agent_memory_conversation_durable_process_test
            PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
        add_test(NAME agent_memory_conversation_durable_process_test
            COMMAND agent_memory_conversation_durable_process_test)
        set_tests_properties(agent_memory_conversation_durable_process_test PROPERTIES TIMEOUT 180)
    endif()

    add_executable(agent_memory_conversation_durable_correction_test
        infrastructure/mdbx/conversation_durable_correction_test.cpp)
    target_link_libraries(agent_memory_conversation_durable_correction_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_conversation_durable_correction_test
        COMMAND agent_memory_conversation_durable_correction_test)
    set_tests_properties(agent_memory_conversation_durable_correction_test PROPERTIES TIMEOUT 120)

    add_executable(agent_memory_conversation_durable_correction_failure_test
        infrastructure/mdbx/conversation_durable_correction_failure_test.cpp)
    target_link_libraries(agent_memory_conversation_durable_correction_failure_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_conversation_durable_correction_failure_test
        COMMAND agent_memory_conversation_durable_correction_failure_test)
    set_tests_properties(agent_memory_conversation_durable_correction_failure_test PROPERTIES TIMEOUT 120)

    add_executable(agent_memory_conversation_durable_native_failure_test
        infrastructure/mdbx/conversation_durable_native_failure_test.cpp)
    target_link_libraries(agent_memory_conversation_durable_native_failure_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_conversation_durable_native_failure_test
        COMMAND agent_memory_conversation_durable_native_failure_test)
    set_tests_properties(agent_memory_conversation_durable_native_failure_test PROPERTIES TIMEOUT 120)

    add_executable(agent_memory_conversation_durable_boundaries_test
        infrastructure/mdbx/conversation_durable_boundaries_test.cpp)
    target_link_libraries(agent_memory_conversation_durable_boundaries_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_conversation_durable_boundaries_test
        COMMAND agent_memory_conversation_durable_boundaries_test)

    add_executable(agent_memory_conversation_durable_failure_test
        infrastructure/mdbx/conversation_durable_failure_test.cpp)
    target_link_libraries(agent_memory_conversation_durable_failure_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    # Each matrix already creates a fresh synchronous fixture per allocation
    # ordinal. Register them separately so unrelated operation lifecycles do
    # not share one timeout; preserve every ordinal and the existing limit.
    foreach(operation IN ITEMS create composite-import edit tombstone restore)
        string(REPLACE "-" "_" operation_name "${operation}")
        add_test(NAME agent_memory_conversation_durable_failure_test_${operation_name}
            COMMAND agent_memory_conversation_durable_failure_test ${operation})
        set_tests_properties(agent_memory_conversation_durable_failure_test_${operation_name}
            PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
    endforeach()

    add_executable(agent_memory_mdbx_conversation_durable_test
        infrastructure/mdbx/mdbx_conversation_durable_test.cpp)
    target_link_libraries(agent_memory_mdbx_conversation_durable_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_mdbx_conversation_durable_test
        COMMAND agent_memory_mdbx_conversation_durable_test)

    add_executable(agent_memory_mdbx_dependency_bulk_retrieval_test
        infrastructure/mdbx/mdbx_dependency_bulk_retrieval_test.cpp)
    target_link_libraries(agent_memory_mdbx_dependency_bulk_retrieval_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_mdbx_dependency_bulk_retrieval_test
        COMMAND agent_memory_mdbx_dependency_bulk_retrieval_test)

    add_executable(agent_memory_mdbx_document_storage_test
        infrastructure/mdbx/mdbx_document_storage_test.cpp
    )

    target_link_libraries(agent_memory_mdbx_document_storage_test
        PRIVATE
            agent_memory::agent_memory
    )

    add_test(
        NAME agent_memory_mdbx_document_storage_test
        COMMAND agent_memory_mdbx_document_storage_test
    )

    add_executable(agent_memory_mdbx_resource_manifest_storage_test
        infrastructure/mdbx/mdbx_resource_manifest_storage_test.cpp
    )

    target_link_libraries(agent_memory_mdbx_resource_manifest_storage_test
        PRIVATE
            agent_memory::agent_memory
            mdbx_containers::mdbx_containers
    )

    add_test(
        NAME agent_memory_mdbx_resource_manifest_storage_test
        COMMAND agent_memory_mdbx_resource_manifest_storage_test
    )

    add_executable(agent_memory_mdbx_prompt_assembly_profile_storage_test
        infrastructure/mdbx/mdbx_prompt_assembly_profile_storage_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_prompt_assembly_profile_storage_test
        PRIVATE
            agent_memory::agent_memory
            mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_prompt_assembly_profile_storage_test
        COMMAND agent_memory_mdbx_prompt_assembly_profile_storage_test
    )

    add_executable(agent_memory_mdbx_canonical_content_store_test
        infrastructure/mdbx/mdbx_canonical_content_store_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_canonical_content_store_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_canonical_content_store_test
        COMMAND agent_memory_mdbx_canonical_content_store_test
    )

    add_executable(agent_memory_mdbx_canonical_navigation_test
        infrastructure/mdbx/mdbx_canonical_navigation_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_canonical_navigation_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_canonical_navigation_test
        COMMAND agent_memory_mdbx_canonical_navigation_test
    )

    add_executable(agent_memory_mdbx_canonical_flat_storage_test
        infrastructure/mdbx/mdbx_canonical_flat_storage_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_canonical_flat_storage_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    # Keep every original check and its 60-second process limit. The oversized
    # create/edit boundaries are independent and each needs its own fresh fixture.
    foreach(scenario history concurrency oversized-create oversized-edit corruption)
        string(REPLACE "-" "_" case_name "${scenario}")
        add_test(NAME agent_memory_mdbx_canonical_flat_storage_${case_name}
            COMMAND agent_memory_mdbx_canonical_flat_storage_test ${scenario})
        set_tests_properties(agent_memory_mdbx_canonical_flat_storage_${case_name} PROPERTIES TIMEOUT 60)
    endforeach()

    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME agent_memory_conversation_current_runner_controls
        COMMAND ${Python3_EXECUTABLE}
            ${PROJECT_SOURCE_DIR}/tools/conversation-qualification/test_run_current_screen.py)
    set_tests_properties(agent_memory_conversation_current_runner_controls PROPERTIES TIMEOUT 20)
    add_executable(agent_memory_flat_markdown_consumer
        infrastructure/mdbx/flat_markdown_consumer.cpp
    )
    target_link_libraries(agent_memory_flat_markdown_consumer
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(NAME agent_memory_flat_markdown_consumer
        COMMAND ${Python3_EXECUTABLE}
            ${PROJECT_SOURCE_DIR}/tools/run-flat-markdown-consumer.py
            --executable $<TARGET_FILE:agent_memory_flat_markdown_consumer>
            --fixture ${PROJECT_SOURCE_DIR}/tests/fixtures/canonical-flat-consumer.md
            --artifacts ${CMAKE_CURRENT_BINARY_DIR}/flat-markdown-consumer-$<CONFIG>
    )
    set_tests_properties(agent_memory_flat_markdown_consumer PROPERTIES TIMEOUT 120)

    add_executable(agent_memory_numeric_storage_conformance
        infrastructure/mdbx/numeric_storage_conformance.cpp
    )
    target_link_libraries(agent_memory_numeric_storage_conformance
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(NAME agent_memory_numeric_storage_conformance
        COMMAND ${Python3_EXECUTABLE}
            ${PROJECT_SOURCE_DIR}/tools/run-numeric-storage-conformance.py
            --executable $<TARGET_FILE:agent_memory_numeric_storage_conformance>
            --artifacts ${CMAKE_CURRENT_BINARY_DIR}/numeric-conformance-$<CONFIG>
    )
    set_tests_properties(agent_memory_numeric_storage_conformance PROPERTIES TIMEOUT 180)
    add_test(NAME agent_memory_numeric_storage_conformance_diagnostics
        COMMAND ${Python3_EXECUTABLE}
            ${PROJECT_SOURCE_DIR}/tools/test-numeric-storage-conformance.py)
    set_tests_properties(agent_memory_numeric_storage_conformance_diagnostics PROPERTIES TIMEOUT 20)

    add_executable(agent_memory_mdbx_canonical_large_body_test
        infrastructure/mdbx/mdbx_canonical_large_body_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_canonical_large_body_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_canonical_large_body_test
        COMMAND agent_memory_mdbx_canonical_large_body_test
    )
    set_tests_properties(agent_memory_mdbx_canonical_large_body_test PROPERTIES TIMEOUT 120)

    add_executable(agent_memory_mdbx_workspace_routing_test
        infrastructure/mdbx/mdbx_workspace_routing_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_workspace_routing_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_workspace_routing_test
        COMMAND agent_memory_mdbx_workspace_routing_test
    )

    add_executable(agent_memory_mdbx_federated_canonical_read_test
        infrastructure/mdbx/mdbx_federated_canonical_read_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_federated_canonical_read_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_federated_canonical_read_test
        COMMAND agent_memory_mdbx_federated_canonical_read_test
    )

    add_executable(agent_memory_mdbx_durable_lexical_document_memory_test
        infrastructure/mdbx/mdbx_durable_lexical_document_memory_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_durable_lexical_document_memory_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_durable_lexical_document_memory_test
        COMMAND agent_memory_mdbx_durable_lexical_document_memory_test
    )

    add_executable(agent_memory_mdbx_persistent_lexical_index_test
        infrastructure/mdbx/mdbx_persistent_lexical_index_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_persistent_lexical_index_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_persistent_lexical_index_test
        COMMAND agent_memory_mdbx_persistent_lexical_index_test
    )

    add_executable(agent_memory_mdbx_persistent_lexical_candidate_adapter_test
        infrastructure/mdbx/mdbx_persistent_lexical_candidate_adapter_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_persistent_lexical_candidate_adapter_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_persistent_lexical_candidate_adapter_test
        COMMAND agent_memory_mdbx_persistent_lexical_candidate_adapter_test
    )

    add_executable(agent_memory_mdbx_segmented_lexical_index_test
        infrastructure/mdbx/mdbx_segmented_lexical_index_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_segmented_lexical_index_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_segmented_lexical_index_test
        COMMAND agent_memory_mdbx_segmented_lexical_index_test
    )

    add_executable(agent_memory_mdbx_segmented_lexical_index_conformance_test
        infrastructure/mdbx/mdbx_segmented_lexical_index_conformance_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_segmented_lexical_index_conformance_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_segmented_lexical_index_conformance_test
        COMMAND agent_memory_mdbx_segmented_lexical_index_conformance_test
    )

    add_executable(agent_memory_mdbx_incremental_segmented_lexical_index_test
        infrastructure/mdbx/mdbx_incremental_segmented_lexical_index_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_incremental_segmented_lexical_index_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_incremental_segmented_lexical_index_test
        COMMAND agent_memory_mdbx_incremental_segmented_lexical_index_test
    )

    add_executable(agent_memory_logical_ownership_test
        infrastructure/mdbx/logical_ownership_test.cpp)
    target_compile_features(agent_memory_logical_ownership_test PRIVATE cxx_std_17)
    if(MSVC)
        # This fixture links directly to the pinned table library, not the
        # Agent Memory target. Do not rely on a provider to propagate
        # the C++17 __cplusplus value used by the table's find overloads.
        target_compile_definitions(agent_memory_logical_ownership_test PRIVATE NOMINMAX)
        target_compile_options(agent_memory_logical_ownership_test PRIVATE /Zc:__cplusplus)
    endif()
    target_link_libraries(agent_memory_logical_ownership_test
        PRIVATE ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_logical_ownership_test
        COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/infrastructure/mdbx/check_logical_ownership.py
            $<TARGET_FILE:agent_memory_logical_ownership_test>)
    set_tests_properties(agent_memory_logical_ownership_test PROPERTIES TIMEOUT 60)

    add_executable(agent_memory_mdbx_resource_importer_test
        infrastructure/mdbx/mdbx_resource_importer_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_resource_importer_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_resource_importer_test
        COMMAND agent_memory_mdbx_resource_importer_test
    )
    # Bound native calls too; releasing a test barrier cannot wake a stuck backend call.
    set_tests_properties(agent_memory_mdbx_resource_importer_test PROPERTIES TIMEOUT 120)

    add_executable(agent_memory_mdbx_knowledge_unit_store_test
        infrastructure/mdbx/mdbx_knowledge_unit_store_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_knowledge_unit_store_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_knowledge_unit_store_test
        COMMAND agent_memory_mdbx_knowledge_unit_store_test
    )

    add_executable(agent_memory_mdbx_storage_identity_mapping_test
        infrastructure/mdbx/mdbx_storage_identity_mapping_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_storage_identity_mapping_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_storage_identity_mapping_test
        COMMAND agent_memory_mdbx_storage_identity_mapping_test
    )

    add_executable(agent_memory_mdbx_knowledge_unit_numeric_key_pilot_test
        infrastructure/mdbx/mdbx_knowledge_unit_numeric_key_pilot_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_knowledge_unit_numeric_key_pilot_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_knowledge_unit_numeric_key_pilot_test
        COMMAND agent_memory_mdbx_knowledge_unit_numeric_key_pilot_test
    )

    add_executable(agent_memory_mdbx_knowledge_unit_typed_store_test
        infrastructure/mdbx/mdbx_knowledge_unit_typed_store_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_knowledge_unit_typed_store_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_knowledge_unit_typed_store_test
        COMMAND agent_memory_mdbx_knowledge_unit_typed_store_test
    )

    add_executable(agent_memory_mdbx_article_to_citation_vertical_test
        infrastructure/mdbx/mdbx_article_to_citation_vertical_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_article_to_citation_vertical_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_article_to_citation_vertical_test
        COMMAND agent_memory_mdbx_article_to_citation_vertical_test
    )

    add_executable(agent_memory_mdbx_raw_markdown_product_ingestion_test
        infrastructure/mdbx/mdbx_raw_markdown_product_ingestion_test.cpp
    )

    add_executable(agent_memory_mdbx_exact_index_generation_test
        infrastructure/mdbx/mdbx_exact_index_generation_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_exact_index_generation_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(NAME agent_memory_mdbx_exact_index_generation_test
        COMMAND agent_memory_mdbx_exact_index_generation_test)
    target_link_libraries(agent_memory_mdbx_raw_markdown_product_ingestion_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_raw_markdown_product_ingestion_test
        COMMAND agent_memory_mdbx_raw_markdown_product_ingestion_test
    )

    add_executable(agent_memory_mdbx_projection_store_test
        infrastructure/mdbx/mdbx_projection_store_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_projection_store_test
        PRIVATE
            agent_memory::agent_memory
            mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_projection_store_test
        COMMAND agent_memory_mdbx_projection_store_test
    )

    add_executable(agent_memory_mdbx_conversation_episode_memory_test
        infrastructure/mdbx/mdbx_conversation_episode_memory_test.cpp)
    target_link_libraries(agent_memory_mdbx_conversation_episode_memory_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_mdbx_conversation_episode_memory_test
        COMMAND agent_memory_mdbx_conversation_episode_memory_test)
    set_tests_properties(agent_memory_mdbx_conversation_episode_memory_test PROPERTIES TIMEOUT 30)

    add_executable(agent_memory_mdbx_runtime_episode_memory_test
        infrastructure/mdbx/mdbx_runtime_episode_memory_test.cpp)
    target_link_libraries(agent_memory_mdbx_runtime_episode_memory_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_mdbx_runtime_episode_memory_test
        COMMAND agent_memory_mdbx_runtime_episode_memory_test)
    set_tests_properties(agent_memory_mdbx_runtime_episode_memory_test PROPERTIES TIMEOUT 30)

    add_executable(agent_memory_episode_destination_process_test
        infrastructure/mdbx/episode_destination_process_test.cpp)
    target_link_libraries(agent_memory_episode_destination_process_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_episode_destination_process_test
        COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/infrastructure/mdbx/check_episode_destination.py
            $<TARGET_FILE:agent_memory_episode_destination_process_test>)
    set_tests_properties(agent_memory_episode_destination_process_test PROPERTIES TIMEOUT 90)

    add_executable(agent_memory_episode_destination_copy_test
        infrastructure/mdbx/episode_destination_copy_test.cpp)
    target_link_libraries(agent_memory_episode_destination_copy_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    if(MINGW)
        # Ensure std::string allocation calls reach the executable's replacement new.
        target_link_options(agent_memory_episode_destination_copy_test PRIVATE -static-libstdc++ -static-libgcc)
    endif()
    add_test(NAME agent_memory_episode_destination_copy_test COMMAND agent_memory_episode_destination_copy_test)
    set_tests_properties(agent_memory_episode_destination_copy_test PROPERTIES TIMEOUT 30)

    add_executable(agent_memory_episode_host_serialization_test
        infrastructure/mdbx/episode_host_serialization_test.cpp)
    target_link_libraries(agent_memory_episode_host_serialization_test
        PRIVATE agent_memory::agent_memory ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET})
    add_test(NAME agent_memory_episode_host_serialization_test COMMAND agent_memory_episode_host_serialization_test)
    set_tests_properties(agent_memory_episode_host_serialization_test PROPERTIES TIMEOUT 60)

    add_executable(agent_memory_mdbx_derived_publication_store_test
        infrastructure/mdbx/mdbx_derived_publication_store_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_derived_publication_store_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_derived_publication_store_test
        COMMAND agent_memory_mdbx_derived_publication_store_test
    )

    add_executable(agent_memory_mdbx_derived_publication_admission_test
        infrastructure/mdbx/mdbx_derived_publication_admission_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_derived_publication_admission_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_derived_publication_admission_test
        COMMAND agent_memory_mdbx_derived_publication_admission_test
    )

    add_executable(agent_memory_mdbx_resource_frontier_fencing_test
        infrastructure/mdbx/mdbx_resource_frontier_fencing_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_resource_frontier_fencing_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_resource_frontier_fencing_test
        COMMAND agent_memory_mdbx_resource_frontier_fencing_test
    )

    add_executable(agent_memory_mdbx_resource_frontier_snapshot_test
        infrastructure/mdbx/mdbx_resource_frontier_snapshot_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_resource_frontier_snapshot_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_resource_frontier_snapshot_test
        COMMAND agent_memory_mdbx_resource_frontier_snapshot_test
    )

    add_executable(agent_memory_mdbx_projection_aware_lexical_retriever_test
        infrastructure/mdbx/mdbx_projection_aware_lexical_retriever_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_projection_aware_lexical_retriever_test
        PRIVATE
            agent_memory::agent_memory
            mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_projection_aware_lexical_retriever_test
        COMMAND agent_memory_mdbx_projection_aware_lexical_retriever_test
    )

    add_executable(agent_memory_mdbx_snapshot_revision_bound_retriever_test
        infrastructure/mdbx/mdbx_snapshot_revision_bound_retriever_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_snapshot_revision_bound_retriever_test
        PRIVATE
            agent_memory::agent_memory
            mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_snapshot_revision_bound_retriever_test
        COMMAND agent_memory_mdbx_snapshot_revision_bound_retriever_test
    )

    add_executable(agent_memory_mdbx_artifact_catalog_test
        infrastructure/mdbx/mdbx_artifact_catalog_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_artifact_catalog_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_artifact_catalog_test
        COMMAND agent_memory_mdbx_artifact_catalog_test
    )
    if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(agent_memory_mdbx_artifact_catalog_process_test
            infrastructure/mdbx/mdbx_artifact_catalog_process_test.cpp)
        target_link_libraries(agent_memory_mdbx_artifact_catalog_process_test
            PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers)
        add_test(NAME agent_memory_mdbx_artifact_catalog_process_test
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/infrastructure/mdbx/check_artifact_catalog_process.py
                $<TARGET_FILE:agent_memory_mdbx_artifact_catalog_process_test>)
        set_tests_properties(agent_memory_mdbx_artifact_catalog_process_test PROPERTIES TIMEOUT 90)
    endif()
    add_executable(agent_memory_mdbx_verified_artifact_hydration_test
        infrastructure/mdbx/mdbx_verified_artifact_hydration_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_verified_artifact_hydration_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_verified_artifact_hydration_test
        COMMAND agent_memory_mdbx_verified_artifact_hydration_test
    )
    add_executable(agent_memory_mdbx_authoritative_article_hydration_test
        infrastructure/mdbx/mdbx_authoritative_article_hydration_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_authoritative_article_hydration_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_authoritative_article_hydration_test
        COMMAND agent_memory_mdbx_authoritative_article_hydration_test
    )
    add_executable(agent_memory_mdbx_shared_unit_projections_conformance_test
        infrastructure/mdbx/mdbx_shared_unit_projections_conformance_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_shared_unit_projections_conformance_test
        PRIVATE agent_memory::agent_memory mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_shared_unit_projections_conformance_test
        COMMAND agent_memory_mdbx_shared_unit_projections_conformance_test
    )

    if(AGENT_MEMORY_ENABLE_JSON)
        add_executable(agent_memory_mdbx_lexical_product_path_qualification_test
            infrastructure/mdbx/mdbx_lexical_product_path_qualification_test.cpp
        )
        target_link_libraries(agent_memory_mdbx_lexical_product_path_qualification_test
            PRIVATE
                agent_memory::agent_memory
                agent_memory::json
                mdbx_containers::mdbx_containers
        )
        set(_agent_memory_lexical_qualification_workload)
        if(AGENT_MEMORY_BUILD_RESEARCH_TESTS)
            list(APPEND _agent_memory_lexical_qualification_workload
                ${CMAKE_BINARY_DIR}/lexical-product-path-smoke-workload.json)
        endif()
        add_test(
            NAME agent_memory_mdbx_lexical_product_path_qualification_test
            COMMAND agent_memory_mdbx_lexical_product_path_qualification_test
                    ${CMAKE_CURRENT_BINARY_DIR}/lexical-product-path-qualification.json
                    ${_agent_memory_lexical_qualification_workload}
        )
    endif()
    if(AGENT_MEMORY_BUILD_RESEARCH_TESTS AND AGENT_MEMORY_ENABLE_JSON)
        set_tests_properties(agent_memory_mdbx_lexical_product_path_qualification_test
            PROPERTIES DEPENDS agent_memory_lexical_product_path_workload_self_test
        )

        add_executable(agent_memory_mdbx_lexical_quality_baseline_test
            infrastructure/mdbx/mdbx_lexical_quality_baseline_test.cpp
        )
        target_link_libraries(agent_memory_mdbx_lexical_quality_baseline_test
            PRIVATE
                agent_memory::agent_memory
                agent_memory::json
                mdbx_containers::mdbx_containers
        )
        add_test(
            NAME agent_memory_mdbx_lexical_quality_baseline_test
            COMMAND agent_memory_mdbx_lexical_quality_baseline_test
                    ${CMAKE_CURRENT_SOURCE_DIR}/../tools/lexical-research/fixtures/independent_retrieval_quality_v1.json
                    ${CMAKE_CURRENT_BINARY_DIR}/lexical-quality-baseline-receipt.json
        )
        set_tests_properties(agent_memory_mdbx_lexical_quality_baseline_test
            PROPERTIES DEPENDS agent_memory_lexical_product_path_workload_self_test
        )
        add_test(
            NAME agent_memory_lexical_quality_evaluation
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/../tools/lexical-research/evaluate_lexical_quality.py
                    --fixture ${CMAKE_CURRENT_SOURCE_DIR}/../tools/lexical-research/fixtures/independent_retrieval_quality_v1.json
                    --receipt ${CMAKE_CURRENT_BINARY_DIR}/lexical-quality-baseline-receipt.json
                    --output ${CMAKE_CURRENT_BINARY_DIR}/lexical-quality-baseline-summary.json
        )
        set_tests_properties(agent_memory_lexical_quality_evaluation
            PROPERTIES DEPENDS agent_memory_mdbx_lexical_quality_baseline_test
        )

        add_executable(agent_memory_mdbx_lexical_quality_freshness_conformance_test
            infrastructure/mdbx/mdbx_lexical_quality_freshness_conformance_test.cpp
        )
        target_link_libraries(agent_memory_mdbx_lexical_quality_freshness_conformance_test
            PRIVATE
                agent_memory::agent_memory
                mdbx_containers::mdbx_containers
        )
        add_test(
            NAME agent_memory_mdbx_lexical_quality_freshness_conformance_test
            COMMAND agent_memory_mdbx_lexical_quality_freshness_conformance_test
        )

        add_executable(agent_memory_mdbx_lexical_quality_scope_conformance_test
            infrastructure/mdbx/mdbx_lexical_quality_scope_conformance_test.cpp
        )
        target_link_libraries(agent_memory_mdbx_lexical_quality_scope_conformance_test
            PRIVATE
                agent_memory::agent_memory
                mdbx_containers::mdbx_containers
        )
        add_test(
            NAME agent_memory_mdbx_lexical_quality_scope_conformance_test
            COMMAND agent_memory_mdbx_lexical_quality_scope_conformance_test
        )
    endif()
    add_executable(agent_memory_mdbx_unit_projections_coownership_test
        infrastructure/mdbx/mdbx_unit_projections_coownership_test.cpp
    )
    target_link_libraries(agent_memory_mdbx_unit_projections_coownership_test
        PRIVATE
            agent_memory::agent_memory
            mdbx_containers::mdbx_containers
    )
    add_test(
        NAME agent_memory_mdbx_unit_projections_coownership_test
        COMMAND agent_memory_mdbx_unit_projections_coownership_test
    )
endif()

add_executable(agent_memory_conversation_source_import_test ingestion/conversation_source_import_test.cpp)
target_link_libraries(agent_memory_conversation_source_import_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_conversation_source_import_test COMMAND agent_memory_conversation_source_import_test)
set_tests_properties(agent_memory_conversation_source_import_test PROPERTIES TIMEOUT 60)

add_executable(agent_memory_conversation_import_failure_test ingestion/conversation_import_failure_test.cpp)
target_link_libraries(agent_memory_conversation_import_failure_test PRIVATE agent_memory::agent_memory)
add_test(NAME agent_memory_conversation_import_failure_test COMMAND agent_memory_conversation_import_failure_test)
set_tests_properties(agent_memory_conversation_import_failure_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
