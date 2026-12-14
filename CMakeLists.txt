cmake_minimum_required(VERSION 3.20)

project(agent-memory-cpp
    VERSION 0.1.0
    DESCRIPTION "Embedded C++17 memory and retrieval toolkit for AI agents"
    LANGUAGES CXX)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(AGENT_MEMORY_TOP_LEVEL OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(AGENT_MEMORY_TOP_LEVEL ON)
endif()

include(cmake/AgentMemoryOptions.cmake)
include(cmake/AgentMemoryDependencies.cmake)
include(cmake/AgentMemoryJson.cmake)

if(AGENT_MEMORY_BUILD_BENCHMARKS AND NOT AGENT_MEMORY_ENABLE_JSON)
    message(FATAL_ERROR
        "AGENT_MEMORY_BUILD_BENCHMARKS requires AGENT_MEMORY_ENABLE_JSON=ON")
endif()

add_library(agent_memory STATIC
    src/agent_memory/chat/Message.cpp
    src/agent_memory/core/LibraryInfo.cpp
    src/agent_memory/domain/Document.cpp
    src/agent_memory/domain/ExternalObjectRef.cpp
    src/agent_memory/domain/Conversation.cpp
    src/agent_memory/domain/conversation_codec.cpp
    src/agent_memory/domain/CanonicalContent.cpp
    src/agent_memory/domain/PromptComposition.cpp
    src/agent_memory/domain/CanonicalNavigation.cpp
    src/agent_memory/domain/Artifact.cpp
    src/agent_memory/domain/Identifiers.cpp
    src/agent_memory/domain/KnowledgeUnit.cpp
    src/agent_memory/domain/Sha256.cpp
    src/agent_memory/domain/Metadata.cpp
    src/agent_memory/domain/MetadataFilter.cpp
    src/agent_memory/domain/Resource.cpp
    src/agent_memory/domain/SearchProjection.cpp
    src/agent_memory/domain/SourceKind.cpp
    src/agent_memory/domain/TypedRepresentation.cpp
    src/agent_memory/embedding/embedding_types.cpp
    src/agent_memory/embedding/enums.cpp
    src/agent_memory/embedding/IEmbedder.cpp
    src/agent_memory/eval/BenchmarkReport.cpp
    src/agent_memory/eval/Evaluation.cpp
    src/agent_memory/eval/IRetrieverAdapter.cpp
    src/agent_memory/eval/RetrievalEvalRunner.cpp
    src/agent_memory/eval/StubRetriever.cpp
    src/agent_memory/facts/Fact.cpp
    src/agent_memory/ingestion/ResourceIndexer.cpp
    src/agent_memory/ingestion/ResourceImporter.cpp
    src/agent_memory/ingestion/StructuralSegmentSet.cpp
    src/agent_memory/index/AggregateBinarySignature.cpp
    src/agent_memory/index/AsymmetricBinarySignatureScorer.cpp
    src/agent_memory/index/PackedTq1Pq8ScorerInternal.cpp
    src/agent_memory/index/AutoencoderBinaryEncoder.cpp
    src/agent_memory/index/BinarySignature.cpp
    src/agent_memory/index/BinarySignatureEncoderRegistry.cpp
    src/agent_memory/index/BinarySignatureInfo.cpp
    src/agent_memory/index/CoordinateSignBinaryEncoder.cpp
    src/agent_memory/index/ExactVectorIndex.cpp
    src/agent_memory/index/FlatBinarySignatureIndex.cpp
    src/agent_memory/index/IBinarySignatureEncoder.cpp
    src/agent_memory/index/IBinarySignatureIndex.cpp
    src/agent_memory/index/ItqRotationBinaryEncoder.cpp
    src/agent_memory/index/IVectorIndex.cpp
    src/agent_memory/index/LearnedProjectionBinaryEncoder.cpp
    src/agent_memory/index/MultiProbeHammingIndex.cpp
    src/agent_memory/index/PcaProjectionBinaryEncoder.cpp
    src/agent_memory/index/RandomizedHadamardBinaryEncoder.cpp
    src/agent_memory/index/RandomHyperplaneBinaryEncoder.cpp
    src/agent_memory/index/VectorSimilarityComputer.cpp
    src/agent_memory/index/VectorIndex.cpp
    src/agent_memory/lexical/ExactLexicalIndex.cpp
    src/agent_memory/lexical/FlatLexicalIndex.cpp
    src/agent_memory/lexical/LexicalSegmentEncoding.cpp
    src/agent_memory/lexical/IChunkEnricher.cpp
    src/agent_memory/lexical/ILexicalIndex.cpp
    src/agent_memory/lexical/IQueryAnalyzer.cpp
    src/agent_memory/lexical/IReranker.cpp
    src/agent_memory/lexical/ITokenDictionary.cpp
    src/agent_memory/lexical/ITokenizer.cpp
    src/agent_memory/lexical/KeywordOverlapIndex.cpp
    src/agent_memory/lexical/Lexical.cpp
    src/agent_memory/lexical/PersistentLexicalIndex.cpp
    src/agent_memory/lexical/StandardTokenizer.cpp
    src/agent_memory/lexical/TokenDictionary.cpp
    src/agent_memory/lexical/Tokenizer.cpp
    src/agent_memory/memory/MemoryObject.cpp
    src/agent_memory/retrieval/BowEmbedder.cpp
    src/agent_memory/retrieval/BowVectorRetriever.cpp
    src/agent_memory/retrieval/BruteForceTopKIndex.cpp
    src/agent_memory/retrieval/ExactLexicalRetriever.cpp
    src/agent_memory/retrieval/ProjectionAwareLexicalRetriever.cpp
    src/agent_memory/retrieval/RevisionBoundRetrieval.cpp
    src/agent_memory/retrieval/RevisionBoundRetrievalTrace.cpp
    src/agent_memory/retrieval/HybridRetrievalEngine.cpp
    src/agent_memory/retrieval/OriginalProjection.cpp
    src/agent_memory/retrieval/IRetrievalEngine.cpp
    src/agent_memory/retrieval/IRetriever.cpp
    src/agent_memory/retrieval/Retrieval.cpp
    src/agent_memory/storage/IDocumentStorage.cpp
    src/agent_memory/storage/CanonicalContentStore.cpp
    src/agent_memory/storage/ConversationStore.cpp
    src/agent_memory/storage/DurableRecordStore.cpp
    src/agent_memory/storage/ConversationStoreInternal.cpp
    src/agent_memory/ingestion/ConversationSourceImporter.cpp
    src/agent_memory/ingestion/ConversationSourceImporterInternal.cpp
    src/agent_memory/infrastructure/mdbx/ConversationDurableCodecInternal.cpp
    src/agent_memory/storage/CanonicalFlatStorage.cpp
    src/agent_memory/storage/CanonicalNavigationStore.cpp
    src/agent_memory/storage/FileRawBlobStore.cpp
    src/agent_memory/storage/FramedZstdCodec.cpp
    src/agent_memory/storage/IKnowledgeUnitStore.cpp
    src/agent_memory/storage/IProjectionStore.cpp
    src/agent_memory/storage/ResourceArtifactBinding.cpp
    src/agent_memory/storage/IDerivedPublicationStore.cpp
    src/agent_memory/storage/DerivedPublicationAdmission.cpp
    src/agent_memory/storage/IResourceIndexRecordOwnerStorage.cpp
    src/agent_memory/storage/IResourceManifestStorage.cpp
    src/agent_memory/storage/IPromptAssemblyProfileStorage.cpp
    src/agent_memory/storage/StorageIdentityMapping.cpp
)

if(AGENT_MEMORY_BUILD_RESEARCH_TESTS)
    set(_r4_sources
        src/agent_memory/index/ModernR4RouteInternal.cpp
        src/agent_memory/index/NonlearnedR4BuilderInternal.cpp)
    target_sources(agent_memory PRIVATE ${_r4_sources} src/agent_memory/index/SharedInt8ScoringInternal.cpp)
    if(AGENT_MEMORY_ENABLE_MDBX)
        target_sources(agent_memory PRIVATE src/agent_memory/infrastructure/mdbx/MdbxPersistentR4Internal.cpp)
        set_property(SOURCE src/agent_memory/infrastructure/mdbx/MdbxKb0RetrievalFacade.cpp APPEND
            PROPERTY COMPILE_DEFINITIONS AGENT_MEMORY_INTERNAL_PRODUCT_COMPACT)
    endif()
    if(MSVC)
        set_property(SOURCE ${_r4_sources} APPEND PROPERTY COMPILE_OPTIONS /fp:strict)
    else()
        set_property(SOURCE ${_r4_sources} APPEND PROPERTY COMPILE_OPTIONS -fno-fast-math -ffp-contract=off)
    endif()
    unset(_r4_sources)
    target_sources(agent_memory PRIVATE src/agent_memory/index/Thq4IntervalAdcInternal.cpp)
endif()
add_library(agent_memory::agent_memory ALIAS agent_memory)

target_compile_features(agent_memory PUBLIC cxx_std_17)

if(MSVC)
    # Public headers and MDBX overloads use __cplusplus to select C++17 APIs.
    target_compile_options(agent_memory PUBLIC /Zc:__cplusplus)
    target_compile_definitions(agent_memory PUBLIC NOMINMAX)
endif()

target_include_directories(agent_memory
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<INSTALL_INTERFACE:include>
)

target_compile_definitions(agent_memory
    PUBLIC
        AGENT_MEMORY_HAS_MDBX=$<BOOL:${AGENT_MEMORY_ENABLE_MDBX}>
        AGENT_MEMORY_ENABLE_JSON=$<BOOL:${AGENT_MEMORY_ENABLE_JSON}>
        AGENT_MEMORY_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
        AGENT_MEMORY_VERSION_MINOR=${PROJECT_VERSION_MINOR}
        AGENT_MEMORY_VERSION_PATCH=${PROJECT_VERSION_PATCH}
        AGENT_MEMORY_ENABLE_ZSTD=$<BOOL:${AGENT_MEMORY_ENABLE_ZSTD}>
)

set_target_properties(agent_memory PROPERTIES
    OUTPUT_NAME agent_memory
    AGENT_MEMORY_VERSION_MAJOR "${PROJECT_VERSION_MAJOR}"
    AGENT_MEMORY_VERSION_MINOR "${PROJECT_VERSION_MINOR}"
    AGENT_MEMORY_VERSION_PATCH "${PROJECT_VERSION_PATCH}"
)

if(AGENT_MEMORY_ENABLE_WARNINGS)
    if(MSVC)
        target_compile_options(agent_memory PRIVATE /W4 /permissive-)
    else()
        target_compile_options(agent_memory PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(AGENT_MEMORY_ENABLE_MDBX)
    target_sources(agent_memory
        PRIVATE
            src/agent_memory/infrastructure/mdbx/MdbxDocumentStorage.cpp
            src/agent_memory/infrastructure/mdbx/MdbxStorageContext.cpp
            src/agent_memory/infrastructure/mdbx/MdbxConversationImportSink.cpp
            src/agent_memory/infrastructure/mdbx/MdbxConversationDurableInternal.cpp
            src/agent_memory/infrastructure/mdbx/MdbxStorageIdentityMapping.cpp
            src/agent_memory/infrastructure/mdbx/MdbxExactIndexGenerationStore.cpp
            src/agent_memory/infrastructure/mdbx/MdbxCompactGenerationInternal.cpp
            src/agent_memory/infrastructure/mdbx/MdbxCompactInt8Internal.cpp
            src/agent_memory/infrastructure/mdbx/MdbxCanonicalContentStore.cpp
            src/agent_memory/infrastructure/mdbx/MdbxCanonicalFlatStorage.cpp
            src/agent_memory/infrastructure/mdbx/MdbxCanonicalContentRouter.cpp
            src/agent_memory/infrastructure/mdbx/MdbxProjectionStore.cpp
            src/agent_memory/infrastructure/mdbx/MdbxDerivedPublicationStore.cpp
            src/agent_memory/infrastructure/mdbx/MdbxArtifactCatalog.cpp
            src/agent_memory/infrastructure/mdbx/MdbxResourceArtifactBindingStore.cpp
            src/agent_memory/infrastructure/mdbx/MdbxVerifiedArtifactHydration.cpp
            src/agent_memory/infrastructure/mdbx/MdbxAuthoritativeArticleHydration.cpp
            src/agent_memory/infrastructure/mdbx/MdbxRawMarkdownProductIngestion.cpp
            src/agent_memory/infrastructure/mdbx/MdbxCurrentDerivedPublicationReader.cpp
            src/agent_memory/infrastructure/mdbx/MdbxSnapshotRevisionBoundRetriever.cpp
            src/agent_memory/infrastructure/mdbx/MdbxKb0RetrievalFacade.cpp
            src/agent_memory/infrastructure/mdbx/MdbxFederatedCanonicalReader.cpp
            src/agent_memory/infrastructure/mdbx/MdbxResourceIndexRecordOwnerStorage.cpp
            src/agent_memory/infrastructure/mdbx/MdbxResourceManifestStorage.cpp
            src/agent_memory/infrastructure/mdbx/MdbxPromptAssemblyProfileStorage.cpp
            src/agent_memory/infrastructure/mdbx/MdbxResourceFrontierSnapshot.cpp
            src/agent_memory/infrastructure/mdbx/MdbxWorkspaceStorageRegistry.cpp
            src/agent_memory/infrastructure/mdbx/MdbxDurableLexicalDocumentMemory.cpp
            src/agent_memory/infrastructure/mdbx/MdbxPersistentLexicalIndex.cpp
            src/agent_memory/infrastructure/mdbx/MdbxPersistentLexicalCandidateAdapter.cpp
            src/agent_memory/infrastructure/mdbx/MdbxSegmentedLexicalIndex.cpp
            src/agent_memory/infrastructure/mdbx/MdbxResourceImporter.cpp
            src/agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitStore.cpp
            src/agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitNumericKeyPilot.cpp
            src/agent_memory/infrastructure/mdbx/MdbxKnowledgeUnitTypedStore.cpp
    )

    agent_memory_provide_mdbx_containers(AGENT_MEMORY_MDBX_CONTAINERS_TARGET)
    add_library(agent_memory_mdbx_dependency INTERFACE IMPORTED GLOBAL)
    set_property(TARGET agent_memory_mdbx_dependency PROPERTY
        INTERFACE_LINK_LIBRARIES "${AGENT_MEMORY_MDBX_CONTAINERS_TARGET}")
    target_link_libraries(agent_memory
        PRIVATE
            agent_memory_mdbx_dependency
    )
endif()

if(AGENT_MEMORY_ENABLE_ZSTD)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/zstd/build/cmake/CMakeLists.txt")
        message(FATAL_ERROR "AGENT_MEMORY_ENABLE_ZSTD requires initialized external/zstd")
    endif()
    # Plain variables intentionally scope the embedded dependency defaults
    # without overwriting a parent project's cache entries.
    set(ZSTD_BUILD_PROGRAMS OFF)
    set(ZSTD_BUILD_TESTS OFF)
    set(ZSTD_BUILD_CONTRIB OFF)
    add_subdirectory(external/zstd/build/cmake ${CMAKE_BINARY_DIR}/zstd EXCLUDE_FROM_ALL)
    target_link_libraries(agent_memory PRIVATE libzstd_static)
endif()

agent_memory_provide_json(AGENT_MEMORY_JSON_TARGET)
if(AGENT_MEMORY_ENABLE_JSON)
    target_sources(agent_memory
        PRIVATE
            src/agent_memory/eval/AutoencoderBinaryArtifact.cpp
            src/agent_memory/eval/AutoencoderBinaryEvaluation.cpp
            src/agent_memory/eval/DatasetLoader.cpp
            src/agent_memory/eval/PrecomputedEmbeddingDataset.cpp
    )
    add_library(agent_memory_json_dependency INTERFACE IMPORTED GLOBAL)
    set_property(TARGET agent_memory_json_dependency PROPERTY
        INTERFACE_LINK_LIBRARIES "${AGENT_MEMORY_JSON_TARGET}")
    target_link_libraries(agent_memory
        PRIVATE
            agent_memory_json_dependency
    )
endif()

if(AGENT_MEMORY_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

if(AGENT_MEMORY_BUILD_BENCHMARKS)
    add_subdirectory(tools/agent-memory-bench)
    add_test(
        NAME agent_memory_exact_selection_self_test
        COMMAND agent-memory-exact-selection-benchmark --self-test
    )
    if(AGENT_MEMORY_ENABLE_MDBX)
        add_executable(agent_memory_segmented_lexical_benchmark
            tools/segmented-lexical-benchmark.cpp
        )
        target_link_libraries(agent_memory_segmented_lexical_benchmark
            PRIVATE agent_memory::agent_memory
                    ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET}
        )
        target_compile_features(agent_memory_segmented_lexical_benchmark
            PRIVATE cxx_std_17
        )
        add_executable(agent_memory_mdbx_canonical_flat_benchmark
            tools/mdbx-canonical-flat-benchmark.cpp
        )
        target_link_libraries(agent_memory_mdbx_canonical_flat_benchmark
            PRIVATE agent_memory::agent_memory
                    nlohmann_json::nlohmann_json
                    ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET}
        )
        target_compile_features(agent_memory_mdbx_canonical_flat_benchmark
            PRIVATE cxx_std_17
        )
        find_package(Git QUIET)
        set(_canonical_bench_revision "unknown")
        set(_canonical_bench_dirty 1)
        if(Git_FOUND)
            execute_process(COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                OUTPUT_VARIABLE _canonical_bench_revision OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET)
            execute_process(COMMAND ${GIT_EXECUTABLE} diff --quiet HEAD
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                RESULT_VARIABLE _canonical_bench_diff_result ERROR_QUIET)
            if(_canonical_bench_diff_result STREQUAL "0")
                set(_canonical_bench_dirty 0)
            endif()
        endif()
        target_compile_definitions(agent_memory_mdbx_canonical_flat_benchmark PRIVATE
            AGENT_MEMORY_CANONICAL_BENCH_REVISION="${_canonical_bench_revision}"
            AGENT_MEMORY_CANONICAL_BENCH_DIRTY=${_canonical_bench_dirty}
            AGENT_MEMORY_CANONICAL_BENCH_COMPILER="${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}"
            AGENT_MEMORY_CANONICAL_BENCH_SYSTEM="${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}"
            AGENT_MEMORY_CANONICAL_BENCH_BUILD="$<CONFIG>")
        add_executable(agent_memory_lexical_retrieval_qualification_r2
            tools/lexical-retrieval-qualification-r2.cpp
        )
        target_link_libraries(agent_memory_lexical_retrieval_qualification_r2
            PRIVATE agent_memory::agent_memory
                    ${AGENT_MEMORY_MDBX_CONTAINERS_TARGET}
        )
        target_compile_features(agent_memory_lexical_retrieval_qualification_r2
            PRIVATE cxx_std_17
        )
        if(AGENT_MEMORY_BUILD_TESTS)
            find_package(Python3 COMPONENTS Interpreter REQUIRED)
            add_test(
                NAME agent_memory_lexical_retrieval_qualification_r2_smoke
                COMMAND $<TARGET_FILE:agent_memory_lexical_retrieval_qualification_r2>
                        ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/fixtures/lexical_retrieval_qualification_r2_corpus.tsv
                        ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/fixtures/lexical_retrieval_qualification_r2_queries.tsv
                        ${CMAKE_CURRENT_BINARY_DIR}/lexical-retrieval-r2-receipt.json
                        ${CMAKE_CURRENT_BINARY_DIR}/lexical-retrieval-r2-mdbx
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_lexical_retrieval_qualification_r2_receipt
                COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/validate_lexical_retrieval_r2.py
                        ${CMAKE_CURRENT_BINARY_DIR}/lexical-retrieval-r2-receipt.json
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            set_tests_properties(
                agent_memory_lexical_retrieval_qualification_r2_receipt
                PROPERTIES DEPENDS agent_memory_lexical_retrieval_qualification_r2_smoke
            )
            add_test(
                NAME agent_memory_lexical_retrieval_qualification_r2_validator_self_test
                COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/validate_lexical_retrieval_r2.py
                        --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_lexical_retrieval_qualification_r2_parallel
                COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/run_lexical_retrieval_r2_parallel.py
                        $<TARGET_FILE:agent_memory_lexical_retrieval_qualification_r2>
                        ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/fixtures/lexical_retrieval_qualification_r2_corpus.tsv
                        ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/fixtures/lexical_retrieval_qualification_r2_queries.tsv
                        ${CMAKE_CURRENT_BINARY_DIR}/lexical-retrieval-r2-parallel-parent
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_lexical_retrieval_qualification_r2_parallel_self_test
                COMMAND ${Python3_EXECUTABLE}
                        ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/run_lexical_retrieval_r2_parallel.py
                        --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
        endif()
    endif()
endif()

if(AGENT_MEMORY_BUILD_TESTS)
    enable_testing()
    if(AGENT_MEMORY_BUILD_RESEARCH_TESTS AND TARGET agent-memory-persistent-lexical-candidate-qualification)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        add_test(NAME agent_memory_persistent_candidate_qualification_native_self_test
            COMMAND agent-memory-persistent-lexical-candidate-qualification --self-test)
        add_test(NAME agent_memory_persistent_candidate_qualification_validator_self_test
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tools/lexical-research/validate_persistent_candidate_qualification.py"
                --self-test)
        add_test(NAME agent_memory_persistent_candidate_qualification_smoke
            COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tools/lexical-research/validate_persistent_candidate_qualification.py"
                --source-root "${PROJECT_SOURCE_DIR}"
                --binary $<TARGET_FILE:agent-memory-persistent-lexical-candidate-qualification>
                --output "${CMAKE_BINARY_DIR}/persistent-candidate-qualification.json"
                --expected-head "${AGENT_MEMORY_CANDIDATE_EXPECTED_HEAD}" --smoke)
    endif()
    if(AGENT_MEMORY_BUILD_RESEARCH_TESTS AND TARGET agent-memory-production-reranker-admission)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        add_test(NAME agent_memory_production_reranker_admission_self_test
            COMMAND agent-memory-production-reranker-admission --self-test)
        add_test(NAME agent_memory_production_reranker_generator_self_test
            COMMAND "${Python3_EXECUTABLE}"
            "${PROJECT_SOURCE_DIR}/tools/agent-memory-bench/generate-production-reranker-variants.py" --self-test)
        add_test(NAME agent_memory_production_reranker_validator_self_test
            COMMAND "${Python3_EXECUTABLE}"
            "${PROJECT_SOURCE_DIR}/tools/agent-memory-bench/validate-production-reranker-admission.py" --self-test)
    endif()
    if(AGENT_MEMORY_BUILD_BENCHMARKS)
        add_test(
            NAME agent_memory_exact_vector_numerical_frontier_self_test
            COMMAND $<TARGET_FILE:agent-memory-exact-vector-numerical-frontier> --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_exact_vector_numerical_frontier_invalid_cli
            COMMAND $<TARGET_FILE:agent-memory-exact-vector-numerical-frontier> --invalid-option
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        set_tests_properties(
            agent_memory_exact_vector_numerical_frontier_invalid_cli
            PROPERTIES
                WILL_FAIL TRUE
        )
    endif()
    if(AGENT_MEMORY_BUILD_EXAMPLES)
        add_test(
            NAME agent_memory_canonical_content_example
            COMMAND $<TARGET_FILE:agent_memory_canonical_content>
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_prompt_composition_example
            COMMAND $<TARGET_FILE:agent_memory_prompt_composition>
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        if(AGENT_MEMORY_ENABLE_MDBX)
            add_test(
                NAME agent_memory_durable_lexical_document_memory_example
                COMMAND $<TARGET_FILE:agent_memory_durable_lexical_document_memory>
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_resource_importer_example
                COMMAND $<TARGET_FILE:agent_memory_resource_importer>
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
        endif()
    endif()
    if(AGENT_MEMORY_BUILD_RESEARCH_TESTS)
        # Research self-tests are opt-in. An explicit request must fail closed
        # when the required Python interpreter is unavailable.
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
        add_test(
            NAME agent_memory_incremental_edit_screen_runner_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-incremental-edit-screen.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_incremental_edit_screen_auditor_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-incremental-edit-screen.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_production_kernel_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-native-production-kernel-control.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_mdbx_batch_sweep_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-native-mdbx-batch-sweep.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_mdbx_batch_sweep_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-native-mdbx-batch-sweep.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_flat_r4_finalist_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-native-flat-and-r4-finalist-wave.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_plsq_flat_reference_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-native-plsq-flat-reference.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_three_mode_bakeoff_inventory_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-three-mode-bakeoff.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_three_mode_bakeoff_completion_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-three-mode-completion.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_tq1_flat_reference_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-native-tq1-flat-reference.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_prototype_ivf_route_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-prototype-ivf-route.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_prototype_ivf_route_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-prototype-ivf-route.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_prototype_ivf_quality_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-prototype-ivf-quality.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_modern_r4_refresh_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-modern-r4-refresh.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_r4_candidate_identity_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-r4-candidate-identity.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_modern_r4_candidate_identity_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-modern-r4-candidate-identity.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_prototype_ivf_calibration_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/calibrate-prototype-ivf.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_packed_lsq_r4_runner_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-packed-lsq-r4.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_packed_lsq_r4_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-packed-lsq-r4.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_packed_lsq_routed_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-packed-lsq-routed.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_packed_plsq_routed_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-packed-plsq-routed.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_packed_int8_routed_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-packed-int8-routed.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_packed_routed_jsonl_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-packed-routed-jsonl.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_packed_tq_routed_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-packed-tq-routed.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_packed_rslm_routed_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-packed-rslm-routed.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_plsq_routed_materializer_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/materialize-plsq-routed-payload.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
    if(AGENT_MEMORY_BUILD_BENCHMARKS)
        add_test(
            NAME agent_memory_mih_native_hot_path_self_test
            COMMAND agent-memory-mih-native-hot-path --self-test
        )
        add_test(
            NAME agent_memory_mih_native_sparse_arbitrary_m_self_test
            COMMAND agent-memory-mih-native-sparse-arbitrary-m --self-test
        )
        add_test(
            NAME agent_memory_mih_global_exact_fixture
            COMMAND agent-memory-mih-native-sparse-arbitrary-m
                --global-exact-fixture
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/mih-global-exact-conformance-v1.json"
        )
        add_test(
            NAME agent_memory_mih_global_exact_fixture_mutation_self_test
            COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/test-mih-global-exact-fixture.py"
                --binary $<TARGET_FILE:agent-memory-mih-native-sparse-arbitrary-m>
                --fixture "${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/mih-global-exact-conformance-v1.json"
        )
        add_test(
            NAME agent_memory_standard_binary_encoder_evaluator_self_test
            COMMAND agent-memory-standard-binary-eval --self-test
        )
        add_test(
            NAME agent_memory_autoencoder_evaluator_self_test
            COMMAND agent-memory-autoencoder-eval --self-test
        )
        add_test(
            NAME agent_memory_neuroute_full_corpus_codec_native_self_test
            COMMAND agent-memory-neuroute-full-corpus-codec --self-test
        )
        add_test(
            NAME agent_memory_exact_lexical_topk_decision_self_test
            COMMAND agent-memory-exact-lexical-topk-decision --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
    endif()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    if(AGENT_MEMORY_BUILD_BENCHMARKS)
        add_test(
            NAME agent_memory_exact_lexical_topk_decision_validator_self_test
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-exact-lexical-topk-decision.py
                --self-test
        )
        add_test(
            NAME agent_memory_exact_lexical_topk_decision_source_transform_self_test
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/generate-exact-lexical-topk-variants.py
                --source-root ${CMAKE_CURRENT_SOURCE_DIR} --self-test
        )
    endif()
    execute_process(
        COMMAND ${Python3_EXECUTABLE} -c "import numpy; import yaml"
        RESULT_VARIABLE AGENT_MEMORY_PYTHON_TOOLS_IMPORT_RESULT
        OUTPUT_QUIET
        ERROR_VARIABLE AGENT_MEMORY_PYTHON_TOOLS_IMPORT_ERROR
    )
    if(NOT AGENT_MEMORY_PYTHON_TOOLS_IMPORT_RESULT EQUAL 0)
        message(FATAL_ERROR
            "Python evaluator self-tests require NumPy and PyYAML from ${Python3_EXECUTABLE}: "
            "${AGENT_MEMORY_PYTHON_TOOLS_IMPORT_ERROR}"
        )
    endif()
    if(Python3_Interpreter_FOUND)
        add_test(
            NAME agent_memory_route_local_ordering_runner_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-route-local-ordering-screen.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_route_local_ordering_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-route-local-ordering-screen.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        if(AGENT_MEMORY_BUILD_BENCHMARKS)
            add_test(
                NAME agent_memory_neuroute_v3_dynamic_planner
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-dynamic-false-positive-v3.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_v3_dynamic_runner_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-dynamic-false-positive-v3.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_v3_dynamic_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-dynamic-false-positive-v3-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_v3_external_planner
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-v3-external-confirmation.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_v3_external_runner_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-v3-external-confirmation.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_v3_external_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-v3-external-confirmation-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_v3_ja_external_planner
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-v3-ja-external-confirmation.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_v3_ja_external_runner_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-v3-ja-external-confirmation.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_v3_ja_external_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-v3-ja-external-confirmation-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_v3_alignment_planner
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-v3-alignment-audit.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_v3_alignment_runner_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-v3-alignment-audit.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_v3_alignment_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-v3-alignment-audit-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_training_sanity_planner
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-training-sanity.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_training_sanity_runner_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-training-sanity.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_training_sanity_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-training-sanity-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_binary_k8_ceiling_runner_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-binary-k8-ceiling.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_binary_k8_ceiling_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-binary-k8-ceiling-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(NAME agent_memory_neuroute_binary_k8_mih_runner_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-binary-k8-mih.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_binary_k8_mih_evidence_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-binary-k8-mih-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(
                NAME agent_memory_neuroute_native_mdbx_cost_planner
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-native-mdbx-cost.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_native_mdbx_cost_materializer_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/materialize-neuroute-native-mdbx-cost.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_native_mdbx_cost_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-native-mdbx-cost-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_relevance_aware_v4_planner
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-relevance-aware-v4.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_relevance_aware_v4_runner_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-relevance-aware-v4.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_relevance_aware_v4_materializer_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/materialize-neuroute-relevance-aware-v4.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_relevance_aware_v4_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-relevance-aware-v4-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_exact_e5_rerank_planner
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-exact-e5-rerank.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_exact_e5_rerank_runner_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-exact-e5-rerank.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_exact_e5_rerank_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-exact-e5-rerank-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_final_representation_planner
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-final-representation.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_final_representation_runner_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-final-representation.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_final_representation_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-final-representation-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_width_scale_budget_planner
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-width-scale-budget.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_width_scale_budget_runner_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-width-scale-budget.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_width_scale_budget_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-width-scale-budget-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(NAME agent_memory_neuroute_conditional_followups_planner
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-conditional-followups.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_conditional_followups_runner_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-conditional-followups.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_conditional_followups_evidence_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-conditional-followups-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_final_codec_planner
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-final-codec.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_final_codec_runner_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-final-codec.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_final_codec_evidence_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-final-codec-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_wider_training_planner
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-wider-training.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_wider_training_runner_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-wider-training.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_wider_training_evidence_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-wider-training-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_random_adc_ceiling_planner
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-random-adc-ceiling.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_random_adc_ceiling_runner_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-random-adc-ceiling.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_random_adc_ceiling_evidence_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-random-adc-ceiling-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_learned_final_reranker_planner
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-learned-final-reranker.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_learned_final_reranker_runner_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-learned-final-reranker.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_learned_final_reranker_evidence_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-learned-final-reranker-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_full_corpus_codec_planner
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-full-corpus-codec.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_full_corpus_codec_materializer_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/materialize-neuroute-full-corpus-codec.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_full_corpus_codec_runner_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-full-corpus-codec.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_full_corpus_codec_evidence_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-full-corpus-codec-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(
                NAME agent_memory_neuroute_frozen_scale_transfer_planner
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-neuroute-frozen-scale-transfer.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_frozen_scale_transfer_runner_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-neuroute-frozen-scale-transfer.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_frozen_scale_transfer_evidence_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-neuroute-frozen-scale-transfer-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_rerank_cost_evidence_packager_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-rerank-cost-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_hamming_cost_evidence_packager_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-hamming-cost-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_variable_width_matrix_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-variable-width-matrix.py
                    self-test
                    --matrix
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-variable-width.example.json
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_variable_width_bootstrap_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/bootstrap-mih-variable-width.py
                    self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_variable_width_evidence_packager_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-variable-width-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_static_width_optimizer_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/optimize-mih-static-width.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_static_width_optimizer_evidence_packager_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-static-width-optimizer-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_static_width_heldout_matrix_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-static-width-heldout.py
                    self-test
                    --contract
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-static-width-heldout.example.json
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_static_width_heldout_bootstrap_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/bootstrap-mih-static-width-heldout.py
                    self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_static_width_heldout_evidence_packager_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-static-width-heldout-evidence.py
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_aware_itq_frontier_matrix_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-aware-itq-frontier.py
                    self-test
                    --contract
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-aware-itq-frontier.example.json
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_aware_itq_frontier_bootstrap_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/bootstrap-mih-aware-itq-frontier.py self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_aware_itq_frontier_evidence_packager_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-aware-itq-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_aware_itq_geometry_diagnosis_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/diagnose-mih-aware-itq-geometry.py
                    --self-test
                    --contract
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-aware-itq-diagnosis.example.json
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_aware_itq_geometry_evidence_packager_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-aware-itq-diagnosis-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_aware_itq_repaired_control_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-aware-itq-repaired-control.py
                    --self-test
                    --contract
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-aware-itq-repaired-control.example.json
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_aware_itq_repaired_control_evidence_packager_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-aware-itq-repaired-control-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_aware_itq_repaired_heldout_frontier_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-aware-itq-repaired-heldout-frontier.py
                    self-test
                    --contract
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-aware-itq-repaired-heldout-frontier.example.json
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_aware_itq_repaired_heldout_evidence_packager_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-aware-itq-repaired-heldout-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_aware_itq_r56_funnel_diagnosis_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/diagnose-mih-aware-itq-r56-funnel.py --self-test --contract ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-aware-itq-r56-funnel.example.json
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mih_aware_itq_r56_funnel_evidence_packager_self_test
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-aware-itq-r56-funnel-evidence.py --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
        endif()
        add_test(
            NAME agent_memory_miracl_ae_preparer_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/prepare-miracl-ae-study.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_miracl_ae_manifest_validator_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-miracl-ae-study.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_e5_materializer_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/materialize-prepared-e5.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_binary_autoencoder_trainer_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/train-binary-autoencoder.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_learned_binary_adc_trainer_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/train-learned-binary-adc.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_nlb_qrels_supervised_trainer_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/train-nlb-qrels-supervised.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_query_aware_hamming_target_trainer_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/train-mih-query-aware-hamming-target.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_query_aware_hamming_target_confirmatory_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-query-aware-hamming-target.py
                self-test
                --contract
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-query-aware-hamming-target.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_query_aware_hamming_target_bootstrap_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/bootstrap-mih-query-aware-hamming-target.py self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_query_aware_hamming_target_evidence_packager_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-query-aware-hamming-target-evidence.py --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_asymmetric_query_projection_trainer_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/train-mih-asymmetric-query-projection.py --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_asymmetric_query_projection_confirmatory_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-asymmetric-query-projection.py self-test --contract ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-asymmetric-query-projection.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_asymmetric_query_projection_bootstrap_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/bootstrap-mih-asymmetric-query-projection.py self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_asymmetric_query_projection_diagnostic_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/diagnose-mih-asymmetric-query-projection.py --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_asymmetric_query_projection_evidence_packager_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-asymmetric-query-projection-evidence.py --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_query_trust_region_trainer_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/train-mih-query-trust-region.py --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_query_trust_region_runner_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-query-trust-region.py self-test --contract ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-query-trust-region.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_query_trust_region_evidence_packager_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-query-trust-region-evidence.py --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_schedule_aware_routing_runner_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-schedule-aware-routing.py self-test --contract ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-schedule-aware-routing.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_schedule_aware_routing_evidence_packager_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-schedule-aware-routing-evidence.py --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_asymmetric_train_selected_heldout_runner_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-asymmetric-train-selected-heldout.py self-test --contract ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-asymmetric-train-selected-heldout.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_asymmetric_train_selected_heldout_evidence_packager_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-asymmetric-train-selected-heldout-evidence.py --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_projection_quantization_evaluator_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/evaluate-projection-quantization.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_banding_evaluator_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/evaluate-mih-banding.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_arbitrary_m_reference_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-arbitrary-m-reference.py
                self-test
                --contract
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-arbitrary-m-reference.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_arbitrary_m_reference_bootstrap_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/bootstrap-mih-arbitrary-m-reference.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_arbitrary_m_reference_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-arbitrary-m-reference-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_canonical_arbitrary_m_frontier_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-canonical-arbitrary-m-frontier.py
                self-test
                --contract
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-canonical-arbitrary-m-frontier.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_canonical_arbitrary_m_frontier_bootstrap_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/bootstrap-mih-canonical-arbitrary-m-frontier.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_canonical_arbitrary_m_frontier_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-canonical-arbitrary-m-frontier-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_progressive_exact_hamming_top_k_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-progressive-exact-hamming-top-k.py
                self-test
                --contract
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-progressive-exact-hamming-top-k.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_progressive_exact_hamming_top_k_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-progressive-exact-hamming-top-k-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_calibrated_weighted_hamming_matrix_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-calibrated-weighted-hamming-matrix.py
                self-test
                --matrix
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-calibrated-weighted-hamming.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_local_approximation_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-local-approximation-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_adc_guided_probing_matrix_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-adc-guided-probing-matrix.py
                self-test
                --matrix
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-adc-guided-probing.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_adc_best_first_matrix_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-adc-best-first-matrix.py self-test --matrix ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-adc-best-first.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_adc_ceiling_evaluator_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/evaluate-mih-adc-ceiling.py self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_adc_ceiling_matrix_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-adc-ceiling-matrix.py self-test --matrix ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-adc-ceiling.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_adc_ceiling_bootstrap_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/bootstrap-mih-adc-ceiling.py self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_adc_ceiling_evidence_packager_self_test
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-adc-ceiling-evidence.py --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_calibration_balanced_bands_matrix_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-calibration-balanced-bands-matrix.py
                self-test
                --matrix
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/mih-calibration-balanced-bands.example.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_ann_cascade_comparison_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/evaluate-ann-cascade.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_ann_cascade_matrix_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-ann-cascade-matrix.py
                self-test
                --matrix
                ${CMAKE_CURRENT_SOURCE_DIR}/guides/experiments/2026-08-10-ann-cascade-comparison-matrix-v1.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_ann_cascade_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-ann-cascade-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_banding_evidence_validator_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-mih-banding-evidence.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_storage_input_materializer_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/materialize-mih-storage-input.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_native_sparse_arbitrary_m_runner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-native-sparse-arbitrary-m.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_true_global_exact_mih_runner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-true-global-exact-mih.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_true_global_exact_mih_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-true-global-exact-mih-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_norouzi_mih_conformance_runner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/verify-norouzi-mih-conformance.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_static_itq_locator_runner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-static-itq-locator.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_static_itq_locator_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-static-itq-locator-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_scale_aware_native_mih_runner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-scale-aware-native-mih.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_scale_aware_native_mih_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-scale-aware-native-mih-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_scale_aware_fixed_r56_spillover_diagnostic_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/diagnose-scale-aware-fixed-r56-spillover.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_fixed_r56_spillover_evidence_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-fixed-r56-spillover-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_scale_aware_fixed_r56_m24_grid_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-scale-aware-fixed-r56-m24-grid.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_scale_aware_fixed_r56_m24_spillover_diagnostic_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/diagnose-scale-aware-fixed-r56-m24-spillover.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_fixed_r56_m24_spillover_evidence_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-fixed-r56-m24-spillover-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_ann_shortlist_quality_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/evaluate-native-ann-shortlists.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_binary_product_locator_runner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-binary-product-locator.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_binary_product_locator_evidence_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-binary-product-locator-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_syndrome_perfect_code_diagnostic_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/diagnose-syndrome-perfect-codes.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_rm_hadamard_locator_runner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-rm-hadamard-locator.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_rm_hadamard_locator_evidence_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-rm-hadamard-locator-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_float_semantic_ivf_planner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-float-semantic-ivf.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_float_semantic_ivf_evidence_validator_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/float_semantic_ivf_evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_binary_centroid_routing_planner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-binary-centroid-routing.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_data_dependent_product_locator_planner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-data-dependent-product-locator.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_overcomplete_centroid_encoder_planner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-overcomplete-centroid-encoder.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_overcomplete_centroid_encoder_runner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-overcomplete-centroid-encoder.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_overcomplete_centroid_encoder_evidence_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-overcomplete-centroid-encoder-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_direct_semantic_address_planner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/plan-direct-learned-semantic-address.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_direct_semantic_address_split_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/materialize-direct-semantic-address-splits.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_direct_semantic_address_runner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-direct-learned-semantic-address.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_direct_semantic_address_evidence_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-direct-learned-semantic-address-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_direct_semantic_address_pool_diagnostic_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/diagnose-direct-semantic-address-pool.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_centroid_free_semantic_address_ranking_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-centroid-free-semantic-address-ranking.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_shared_learned_semantic_address_encoder_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-shared-learned-semantic-address-encoder.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_shared_learned_semantic_address_normalization_audit_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-shared-learned-semantic-address-normalization.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_local_centroid_refinement_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-native-local-centroid-refinement.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_ann_backend_calibration_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-native-ann-backend-calibration.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_ann_backend_calibration_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-native-ann-backend-calibration-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_ann_confirmation_scale_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-native-ann-confirmation-scale.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_ann_confirmation_bootstrap_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/bootstrap-native-ann-confirmation.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_ann_confirmation_mih_diagnostic_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/diagnose-native-ann-confirmation-mih.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_ann_confirmation_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-native-ann-confirmation-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_native_cost_aware_selection_runner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mih-native-cost-aware-selection.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_native_cost_aware_selection_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-native-cost-aware-selection-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_native_sparse_arbitrary_m_evidence_packager_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-native-sparse-arbitrary-m-evidence.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_scale_aware_native_mih_preflight_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/preflight-scale-aware-native-mih.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mih_storage_evidence_writer_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/write-mih-storage-evidence.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        if(AGENT_MEMORY_ENABLE_MDBX AND AGENT_MEMORY_BUILD_BENCHMARKS)
            add_test(
                NAME agent_memory_mih_storage_benchmark_self_test
                COMMAND
                    $<TARGET_FILE:agent-memory-mih-storage-bench>
                    --self-test
                    ${CMAKE_CURRENT_BINARY_DIR}/mih-storage-benchmark-self-test.mdbx
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_native_mdbx_cost_self_test
                COMMAND
                    $<TARGET_FILE:agent-memory-neuroute-native-mdbx-cost>
                    --self-test
                    ${CMAKE_CURRENT_BINARY_DIR}/neuroute-native-mdbx-cost-self-test.mdbx
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_native_thq_mdbx_serving_lifecycle_self_test
                COMMAND
                    $<TARGET_FILE:agent-memory-native-thq-mdbx-serving>
                    --lifecycle-smoke
                    ${CMAKE_CURRENT_BINARY_DIR}/native-thq-mdbx-serving-lifecycle-self-test.mdbx
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_native_thq_mdbx_serving_integer_key_self_test
                COMMAND
                    $<TARGET_FILE:agent-memory-native-thq-mdbx-serving>
                    --integer-key-self-test
                    ${CMAKE_CURRENT_BINARY_DIR}/native-thq-mdbx-serving-integer-key-self-test.mdbx
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_mdbx_finalist_harness_self_test
                COMMAND
                    $<TARGET_FILE:agent-memory-mdbx-finalist-harness>
                    --self-test
                    ${CMAKE_CURRENT_BINARY_DIR}/mdbx-finalist-harness-self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
        endif()
        if(AGENT_MEMORY_BUILD_BENCHMARKS)
            add_test(
                NAME agent_memory_neuroute_exact_e5_rerank_native_self_test
                COMMAND
                    $<TARGET_FILE:agent-memory-neuroute-exact-e5-rerank>
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_neuroute_final_representation_native_self_test
                COMMAND
                    $<TARGET_FILE:agent-memory-neuroute-final-representation>
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(NAME agent_memory_neuroute_int6_codec_native_self_test
                COMMAND $<TARGET_FILE:agent-memory-neuroute-int6-codec> --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
            add_test(NAME agent_memory_neuroute_final_codec_native_self_test
                COMMAND $<TARGET_FILE:agent-memory-neuroute-final-codec> --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
        endif()
        add_test(
            NAME agent_memory_pq_opq_evaluator_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/evaluate-pq-opq.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_pq_opq_evidence_validator_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-pq-opq-evidence.py
                self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_nlb_retrieval_finetuner_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/fine-tune-nlb-retrieval.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_nlb_median_threshold_calibrator_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/calibrate-nlb-median-threshold.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_nlb_pilot_gate_validator_self_test
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-nlb-pilot-gates.py
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        execute_process(
            COMMAND ${Python3_EXECUTABLE} -c "import yaml"
            RESULT_VARIABLE AGENT_MEMORY_PYYAML_IMPORT_RESULT
            OUTPUT_QUIET
            ERROR_QUIET
        )
        if(AGENT_MEMORY_PYYAML_IMPORT_RESULT EQUAL 0)
            add_test(
                NAME agent_memory_dbi_manifest_validate
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/validate-dbi-manifest.py
                    ${CMAKE_CURRENT_SOURCE_DIR}/guides/dbi-manifest.yaml
                    --tz
                    ${CMAKE_CURRENT_SOURCE_DIR}/guides/mdbx-containers-extension-tz.md
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_dbi_manifest_validator_self_test
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/validate-dbi-manifest.py
                    ${CMAKE_CURRENT_SOURCE_DIR}/guides/dbi-manifest.yaml
                    --self-test
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
        else()
            message(STATUS "PyYAML not found; skipping DBI manifest validator tests")
        endif()
    else()
        message(STATUS "Python3 interpreter not found; skipping DBI manifest validator tests")
    endif()
    if(AGENT_MEMORY_BUILD_BENCHMARKS)
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
        add_test(
            NAME agent_memory_exact_vector_index_decision
            COMMAND
                ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate_exact_vector_index_decision.py
                --executable $<TARGET_FILE:agent-memory-exact-vector-index-decision>
                --raw ${CMAKE_CURRENT_BINARY_DIR}/exact-vector-index-decision.json
                --receipt ${CMAKE_CURRENT_BINARY_DIR}/exact-vector-index-decision.receipt.json
                --sidecar ${CMAKE_CURRENT_BINARY_DIR}/exact-vector-index-decision.sha256
                --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_synthetic_sweep
            COMMAND
                $<TARGET_FILE:agent-memory-bench>
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/synthetic-sweep.example.json
                ${CMAKE_CURRENT_BINARY_DIR}/synthetic-sweep-ctest.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_synthetic_binary_flat_vs_float
            COMMAND
                $<TARGET_FILE:agent-memory-bench>
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/synthetic-binary-flat-vs-float.example.json
                ${CMAKE_CURRENT_BINARY_DIR}/synthetic-binary-flat-vs-float-ctest.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_synthetic_binary_rerank_grid
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_BENCH_EXE=$<TARGET_FILE:agent-memory-bench>
                -DAGENT_MEMORY_BENCH_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/synthetic-binary-rerank-grid-smoke.example.json
                -DAGENT_MEMORY_BENCH_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/synthetic-binary-rerank-grid-ctest.json
                -DAGENT_MEMORY_BENCH_WORKDIR=${CMAKE_CURRENT_SOURCE_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-binary-rerank-grid-smoke.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_precomputed_embedding_binary_rerank_grid
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_BENCH_EXE=$<TARGET_FILE:agent-memory-bench>
                -DAGENT_MEMORY_BENCH_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/precomputed-embedding-binary-rerank-grid-smoke.example.json
                -DAGENT_MEMORY_BENCH_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/precomputed-embedding-binary-rerank-grid-ctest.json
                -DAGENT_MEMORY_BENCH_WORKDIR=${CMAKE_CURRENT_SOURCE_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-precomputed-embedding-binary-rerank-smoke.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_precomputed_embedding_artifact_verify_tiny
            COMMAND
                $<TARGET_FILE:agent-memory-precomputed-artifact-verify>
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-tiny.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_precomputed_embedding_artifact_verify_negative
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_PRECOMPUTED_ARTIFACT_VERIFY_EXE=$<TARGET_FILE:agent-memory-precomputed-artifact-verify>
                -DAGENT_MEMORY_PRECOMPUTED_EMBEDDING_DATASET=${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-tiny.json
                -DAGENT_MEMORY_PRECOMPUTED_EMBEDDING_NEGATIVE_WORKDIR=${CMAKE_CURRENT_BINARY_DIR}/precomputed-embedding-artifact-negative
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-precomputed-embedding-artifact-negative.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_precomputed_embedding_artifact_verify_canonicalization
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_PRECOMPUTED_ARTIFACT_VERIFY_EXE=$<TARGET_FILE:agent-memory-precomputed-artifact-verify>
                -DAGENT_MEMORY_PRECOMPUTED_EMBEDDING_DATASET=${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-tiny.json
                -DAGENT_MEMORY_PRECOMPUTED_EMBEDDING_CANONICAL_WORKDIR=${CMAKE_CURRENT_BINARY_DIR}/precomputed-embedding-artifact-canonical
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-precomputed-embedding-artifact-canonicalization.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_precomputed_embedding_binary_rerank_grid_medium
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_BENCH_EXE=$<TARGET_FILE:agent-memory-bench>
                -DAGENT_MEMORY_BENCH_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/precomputed-embedding-binary-rerank-grid-medium.example.json
                -DAGENT_MEMORY_BENCH_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/precomputed-embedding-binary-rerank-grid-medium-ctest.json
                -DAGENT_MEMORY_BENCH_WORKDIR=${CMAKE_CURRENT_SOURCE_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-precomputed-embedding-binary-rerank-medium.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_precomputed_embedding_artifact_verify_medium
            COMMAND
                $<TARGET_FILE:agent-memory-precomputed-artifact-verify>
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-medium.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_precomputed_embedding_binary_rerank_grid_external_hash
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_BENCH_EXE=$<TARGET_FILE:agent-memory-bench>
                -DAGENT_MEMORY_BENCH_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/precomputed-embedding-binary-rerank-grid-external-hash.example.json
                -DAGENT_MEMORY_BENCH_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/precomputed-embedding-binary-rerank-grid-external-hash-ctest.json
                -DAGENT_MEMORY_BENCH_WORKDIR=${CMAKE_CURRENT_SOURCE_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-precomputed-embedding-binary-rerank-external-hash.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_precomputed_embedding_artifact_verify_external_hash
            COMMAND
                $<TARGET_FILE:agent-memory-precomputed-artifact-verify>
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-external-hash.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_precomputed_embedding_binary_rerank_grid_minilm
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_BENCH_EXE=$<TARGET_FILE:agent-memory-bench>
                -DAGENT_MEMORY_BENCH_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/precomputed-embedding-binary-rerank-grid-minilm.example.json
                -DAGENT_MEMORY_BENCH_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/precomputed-embedding-binary-rerank-grid-minilm-l6-v2-ctest.json
                -DAGENT_MEMORY_BENCH_WORKDIR=${CMAKE_CURRENT_SOURCE_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-precomputed-embedding-binary-rerank-minilm.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_precomputed_embedding_artifact_verify_minilm
            COMMAND
                $<TARGET_FILE:agent-memory-precomputed-artifact-verify>
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-minilm-l6-v2.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_precomputed_embedding_binary_rerank_grid_minilm_large
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_BENCH_EXE=$<TARGET_FILE:agent-memory-bench>
                -DAGENT_MEMORY_BENCH_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/precomputed-embedding-binary-rerank-grid-minilm-large.example.json
                -DAGENT_MEMORY_BENCH_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/precomputed-embedding-binary-rerank-grid-minilm-l6-v2-large-ctest.json
                -DAGENT_MEMORY_BENCH_WORKDIR=${CMAKE_CURRENT_SOURCE_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-precomputed-embedding-binary-rerank-minilm-large.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_precomputed_embedding_artifact_verify_minilm_large
            COMMAND
                $<TARGET_FILE:agent-memory-precomputed-artifact-verify>
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-minilm-l6-v2-large.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_precomputed_embedding_binary_rerank_grid_multilingual_e5_small
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_BENCH_EXE=$<TARGET_FILE:agent-memory-bench>
                -DAGENT_MEMORY_BENCH_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/precomputed-embedding-binary-rerank-grid-multilingual-e5-small.example.json
                -DAGENT_MEMORY_BENCH_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/precomputed-embedding-binary-rerank-grid-multilingual-e5-small-ctest.json
                -DAGENT_MEMORY_BENCH_WORKDIR=${CMAKE_CURRENT_SOURCE_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-precomputed-embedding-binary-rerank-multilingual-e5-small.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_precomputed_embedding_artifact_verify_multilingual_e5_small
            COMMAND
                $<TARGET_FILE:agent-memory-precomputed-artifact-verify>
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-multilingual-e5-small.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        if(Python3_Interpreter_FOUND)
            add_test(
                NAME agent_memory_precomputed_embedding_external_hash_regeneration
                COMMAND
                    ${CMAKE_COMMAND}
                    -DAGENT_MEMORY_PYTHON_EXECUTABLE=${Python3_EXECUTABLE}
                    -DAGENT_MEMORY_PRECOMPUTED_EXTERNAL_HASH_GENERATOR=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/generate-precomputed-external-hash-fixture.py
                    -DAGENT_MEMORY_PRECOMPUTED_EXTERNAL_HASH_FIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-external-hash.json
                    -DAGENT_MEMORY_PRECOMPUTED_EXTERNAL_HASH_REGEN_WORKDIR=${CMAKE_CURRENT_BINARY_DIR}/precomputed-embedding-external-hash-regeneration
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-precomputed-embedding-external-hash-regeneration.cmake
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_precomputed_embedding_content_contract_minilm
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/verify-precomputed-fixture-content-contract.py
                    --fixture
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-minilm-l6-v2.json
                    --contract
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/precomputed_fixture_contract.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_precomputed_embedding_content_contract_minilm_large
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/verify-precomputed-fixture-content-contract.py
                    --fixture
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-minilm-l6-v2-large.json
                    --contract
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/precomputed_fixture_large_contract.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_precomputed_embedding_content_contract_multilingual_e5_small
                COMMAND
                    ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/verify-precomputed-fixture-content-contract.py
                    --fixture
                    ${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-multilingual-e5-small.json
                    --contract
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/precomputed_fixture_multilingual_e5_contract.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
            add_test(
                NAME agent_memory_precomputed_embedding_content_contract_negative
                COMMAND
                    ${CMAKE_COMMAND}
                    -DAGENT_MEMORY_PYTHON_EXECUTABLE=${Python3_EXECUTABLE}
                    -DAGENT_MEMORY_PRECOMPUTED_CONTENT_CONTRACT_VERIFY=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/verify-precomputed-fixture-content-contract.py
                    -DAGENT_MEMORY_PRECOMPUTED_CONTENT_CONTRACT_FIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/tests/eval/fixtures/precomputed-embedding-minilm-l6-v2.json
                    -DAGENT_MEMORY_PRECOMPUTED_CONTENT_CONTRACT_MODULE=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/precomputed_fixture_contract.py
                    -DAGENT_MEMORY_PRECOMPUTED_CONTENT_CONTRACT_NEGATIVE_WORKDIR=${CMAKE_CURRENT_BINARY_DIR}/precomputed-embedding-content-contract-negative
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-precomputed-fixture-content-contract-negative.cmake
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            )
        else()
            message(WARNING
                "Python3 interpreter not found; skipping Python-based precomputed fixture tests")
        endif()
        add_test(
            NAME agent_memory_benchmark_cli_hamming_hot_path
            COMMAND
                $<TARGET_FILE:agent-memory-hamming-hot-path-bench>
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/hamming-hot-path-smoke.example.json
                ${CMAKE_CURRENT_BINARY_DIR}/hamming-hot-path-ctest.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_aggregate_signature_smoke
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_AGGREGATE_BENCH_EXE=$<TARGET_FILE:agent-memory-aggregate-signature-bench>
                -DAGENT_MEMORY_AGGREGATE_BENCH_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/aggregate-signature-smoke.example.json
                -DAGENT_MEMORY_AGGREGATE_BENCH_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/aggregate-signature-smoke-ctest.json
                -DAGENT_MEMORY_AGGREGATE_BENCH_WORKDIR=${CMAKE_CURRENT_SOURCE_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-aggregate-signature-smoke.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_binary_lifecycle_smoke
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_BINARY_LIFECYCLE_BENCH_EXE=$<TARGET_FILE:agent-memory-binary-lifecycle-bench>
                -DAGENT_MEMORY_BINARY_LIFECYCLE_BENCH_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/binary-lifecycle-smoke.example.json
                -DAGENT_MEMORY_BINARY_LIFECYCLE_BENCH_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/binary-lifecycle-smoke-ctest.json
                -DAGENT_MEMORY_BINARY_LIFECYCLE_BENCH_WORKDIR=${CMAKE_CURRENT_SOURCE_DIR}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-binary-lifecycle-smoke.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_benchmark_cli_binary_lifecycle_config_compat
            COMMAND
                ${CMAKE_COMMAND}
                -DAGENT_MEMORY_BINARY_LIFECYCLE_BENCH_EXE=$<TARGET_FILE:agent-memory-binary-lifecycle-bench>
                -DAGENT_MEMORY_BINARY_LIFECYCLE_COMPAT_WORKDIR=${CMAKE_CURRENT_BINARY_DIR}/binary-lifecycle-config-compat
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/validate-binary-lifecycle-config-compat.cmake
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_full_corpus_codec_benchmark_self_test
            COMMAND $<TARGET_FILE:agent-memory-native-full-corpus-codec-benchmark> --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_plsq_benchmark_self_test
            COMMAND $<TARGET_FILE:agent-memory-native-plsq-benchmark> --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_tq1_pq_direct_benchmark_self_test
            COMMAND $<TARGET_FILE:agent-memory-native-tq1-pq-direct-benchmark> --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_tq1_pq_direct_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-native-tq1-pq-direct.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_rslm1_benchmark_self_test
            COMMAND $<TARGET_FILE:agent-memory-native-rslm1-benchmark> --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_rslm1_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-native-rslm1-benchmark.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_plsq_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-native-plsq-benchmark.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_mdbx_serving_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-native-mdbx-serving.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_fresh_qrels_evaluation_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/evaluate-fresh-qrels.py
                    self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mdbx_packed_prototype_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-mdbx-prototype.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_candidate_stream_export_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/export-candidate-stream.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_mdbx_layout_sweep_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-native-mdbx-layout-sweep.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_mdbx_layout_sweep_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-native-mdbx-layout-sweep.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mdbx_finalist_batch_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-mdbx-finalist-batch.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mdbx_finalist_fixture_contract_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/prepare-mdbx-finalist-fixture.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mdbx_compression_screen_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-mdbx-compression-screen.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mdbx_compression_screen_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-mdbx-compression-screen.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_finalist_serving_audit_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/audit-native-finalist-serving-wave.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_native_full_corpus_candidate_gate_reference_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-native-full-corpus-candidate-gate.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_thq4_residual_frontier_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-thq4-residual-frontier.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_thq_residual_stage_local_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-thq-residual-stage-local.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_thq_residual_extended_frontier_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-thq-residual-extended-frontier.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_thq_learned_decoder_stage_local_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-thq-learned-decoder-stage-local.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_thq_retrieval_distill_stage_local_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-thq-retrieval-distill-stage-local.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_thq_learned_latent_stage_local_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-thq-learned-latent-stage-local.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_thq_rq_stage_local_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/agent-memory-bench/run-thq-rq-stage-local.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
    endif() # Python3_Interpreter_FOUND
    endif() # AGENT_MEMORY_BUILD_RESEARCH_TESTS
    if(AGENT_MEMORY_BUILD_RESEARCH_TESTS)
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
        add_test(
            NAME agent_memory_lexical_product_path_feasibility_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/validate_product_path_feasibility.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_bge_m3_sparse_pilot_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/bge-m3/run_bge_m3_sparse_pilot.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_lexical_retrieval_qualification_r1_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/validate_lexical_retrieval_qualification.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_independent_retrieval_quality_fixture_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/validate_independent_retrieval_quality.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_lexical_product_path_workload_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/generate_product_path_workload.py
                    --profile smoke
                    --self-test
                    --output ${CMAKE_BINARY_DIR}/lexical-product-path-smoke-workload.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_lexical_quality_evaluation_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/lexical-research/evaluate_lexical_quality.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
    endif() # AGENT_MEMORY_BUILD_RESEARCH_TESTS
    if(AGENT_MEMORY_BUILD_BENCHMARKS AND AGENT_MEMORY_ENABLE_MDBX)
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
        add_test(
            NAME agent_memory_mdbx_canonical_flat_benchmark_self_test
            COMMAND $<TARGET_FILE:agent_memory_mdbx_canonical_flat_benchmark> --self-test
                    --raw ${CMAKE_CURRENT_BINARY_DIR}/canonical-comparison-smoke.tsv
                    --receipt ${CMAKE_CURRENT_BINARY_DIR}/canonical-comparison-smoke.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        )
        add_test(NAME agent_memory_mdbx_canonical_flat_benchmark_receipt_replay
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/validate-mdbx-canonical-flat-benchmark.py
                --allow-smoke --raw ${CMAKE_CURRENT_BINARY_DIR}/canonical-comparison-smoke.tsv
                --receipt ${CMAKE_CURRENT_BINARY_DIR}/canonical-comparison-smoke.json)
        set_tests_properties(agent_memory_mdbx_canonical_flat_benchmark_receipt_replay
            PROPERTIES DEPENDS agent_memory_mdbx_canonical_flat_benchmark_self_test)
        set_tests_properties(agent_memory_mdbx_canonical_flat_benchmark_self_test
            agent_memory_mdbx_canonical_flat_benchmark_receipt_replay PROPERTIES TIMEOUT 60)
        add_test(NAME agent_memory_mdbx_canonical_flat_benchmark_retained_receipt_replay
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tools/validate-mdbx-canonical-flat-benchmark.py
                --raw .artifacts/canonical-comparison-v2/balanced-5-60min.tsv
                --receipt .artifacts/canonical-comparison-v2/balanced-5-60min.receipt.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
        set_tests_properties(agent_memory_mdbx_canonical_flat_benchmark_retained_receipt_replay
            PROPERTIES TIMEOUT 30)
        add_test(
            NAME agent_memory_mdbx_canonical_flat_benchmark_validator_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/validate-mdbx-canonical-flat-benchmark.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_mdbx_canonical_flat_benchmark_launch_controls
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/test-mdbx-canonical-comparison.py
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        set_tests_properties(agent_memory_mdbx_canonical_flat_benchmark_launch_controls
            PROPERTIES TIMEOUT 30)
        add_test(
            NAME agent_memory_segmented_lexical_benchmark_contract
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/validate-segmented-lexical-benchmark.py
                    --binary $<TARGET_FILE:agent_memory_segmented_lexical_benchmark>
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_segmented_lexical_benchmark_receipt_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/summarize-segmented-lexical-benchmark.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_segmented_lexical_qualification_validator_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/validate-segmented-qualification.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_segmented_lexical_qualification_timeout_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/run-segmented-qualification.py
                    --timeout-self-test
                    --fixture-binary $<TARGET_FILE:agent_memory_segmented_lexical_benchmark>
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_segmented_lexical_qualification_corpus_self_test
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/generate-segmented-qualification-corpus.py
                    --self-test
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
        add_test(
            NAME agent_memory_segmented_lexical_qualification_receipt_replay
            COMMAND ${Python3_EXECUTABLE}
                    ${CMAKE_CURRENT_SOURCE_DIR}/tools/validate-segmented-qualification.py
                    --raw ${CMAKE_CURRENT_SOURCE_DIR}/guides/experiments/2026-10-27-seg-v2-qualification.raw.tsv
                    --receipt ${CMAKE_CURRENT_SOURCE_DIR}/guides/experiments/2026-10-27-seg-v2-qualification.receipt.json
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        )
    endif()
    if(AGENT_MEMORY_BUILD_BENCHMARKS)
        # This control is a bounded C++ research executable, not a full
        # research-test matrix; keep it available when research tests are off.
        add_test(
            NAME agent_memory_reranker_admission_scaling_self_test
            COMMAND agent-memory-reranker-admission-scaling --self-test
        )
    endif()
    add_subdirectory(tests)
endif()

include(CMakePackageConfigHelpers)

set(_AGENT_MEMORY_PACKAGE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/agent_memory")

install(TARGETS agent_memory
    EXPORT agent_memoryTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(DIRECTORY src/agent_memory/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/agent_memory
    FILES_MATCHING
        PATTERN "SharedInt8ScoringInternal.hpp" EXCLUDE
        PATTERN "Thq4IntervalAdcInternal.hpp" EXCLUDE
        PATTERN "CanonicalContentStoreInternal.hpp" EXCLUDE
        PATTERN "ConversationSourceImporterInternal.hpp" EXCLUDE
        PATTERN "ConversationStoreInternal.hpp" EXCLUDE
        PATTERN "ConversationDurableCodecInternal.hpp" EXCLUDE
        PATTERN "ExternalObjectRefEncodingInternal.hpp" EXCLUDE
        PATTERN "ConversationReadDiagnosticsInternal.hpp" EXCLUDE
        PATTERN "MdbxConversationDurableInternal.hpp" EXCLUDE
        PATTERN "MdbxExactIndexGenerationStoreInternal.hpp" EXCLUDE
        PATTERN "MdbxKnowledgeUnitReadInternal.hpp" EXCLUDE
        PATTERN "MdbxPointReadBudgetInternal.hpp" EXCLUDE
        PATTERN "MdbxPersistentLexicalReadInternal.hpp" EXCLUDE
        PATTERN "FlatLexicalReplayInternal.hpp" EXCLUDE
        PATTERN "MdbxProjectionReadInternal.hpp" EXCLUDE
        PATTERN "MdbxResourceManifestReadInternal.hpp" EXCLUDE
        PATTERN "MdbxArtifactMetadataReadInternal.hpp" EXCLUDE
        PATTERN "MdbxRawMarkdownSourceReadInternal.hpp" EXCLUDE
        PATTERN "FileRawBlobStoreInternal.hpp" EXCLUDE
        PATTERN "MdbxCompactGenerationInternal.hpp" EXCLUDE
        PATTERN "MdbxCompactInt8Internal.hpp" EXCLUDE
        PATTERN "MdbxKb0CompactReadInternal.hpp" EXCLUDE
        PATTERN "MdbxPersistentR4Internal.hpp" EXCLUDE
        PATTERN "RecordLogicalCharge.hpp" EXCLUDE
        PATTERN "ModernR4RouteInternal.hpp" EXCLUDE
        PATTERN "NonlearnedR4BuilderInternal.hpp" EXCLUDE
        PATTERN "PackedTq1Pq8ScorerInternal.hpp" EXCLUDE
        PATTERN "*.hpp"
        PATTERN "*.h"
        PATTERN "*.ipp"
)

file(GLOB _AGENT_MEMORY_PUBLIC_ROOT_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.hpp"
)
install(FILES ${_AGENT_MEMORY_PUBLIC_ROOT_HEADERS}
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(EXPORT agent_memoryTargets
    FILE agent_memoryTargets.cmake
    NAMESPACE agent_memory::
    DESTINATION ${_AGENT_MEMORY_PACKAGE_INSTALL_DIR}
)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/agent_memoryConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/agent_memoryConfig.cmake
    INSTALL_DESTINATION ${_AGENT_MEMORY_PACKAGE_INSTALL_DIR}
    NO_CHECK_REQUIRED_COMPONENTS_MACRO
)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/agent_memoryConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY ExactVersion
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/agent_memoryConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/agent_memoryConfigVersion.cmake
    DESTINATION ${_AGENT_MEMORY_PACKAGE_INSTALL_DIR}
)
