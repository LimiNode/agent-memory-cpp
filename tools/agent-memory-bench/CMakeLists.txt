add_executable(agent-memory-bench
    main.cpp
)

target_link_libraries(agent-memory-bench
    PRIVATE
        agent_memory::agent_memory
    agent_memory::json
)

add_executable(agent-memory-exact-vector-index-decision
    exact_vector_index_decision.cpp
)

target_link_libraries(agent-memory-exact-vector-index-decision
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

add_executable(agent-memory-exact-vector-numerical-frontier
    exact_vector_numerical_frontier.cpp
)

target_link_libraries(agent-memory-exact-vector-numerical-frontier
    PRIVATE
        agent_memory::json
)

execute_process(
    COMMAND git -C "${PROJECT_SOURCE_DIR}" rev-parse HEAD
    RESULT_VARIABLE agent_memory_numerical_frontier_git_result
    OUTPUT_VARIABLE agent_memory_numerical_frontier_source_commit
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
string(LENGTH "${agent_memory_numerical_frontier_source_commit}" agent_memory_numerical_frontier_source_commit_length)
if(NOT agent_memory_numerical_frontier_git_result EQUAL 0 OR
   NOT agent_memory_numerical_frontier_source_commit_length EQUAL 40 OR
   NOT "${agent_memory_numerical_frontier_source_commit}" MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR
        "Exact-vector numerical frontier requires a 40-character lowercase source Git SHA")
endif()
set(AGENT_MEMORY_NUMERICAL_FRONTIER_EXPECTED_PR_HEAD_SHA
    "${agent_memory_numerical_frontier_source_commit}"
    CACHE STRING
    "Expected pull-request head SHA recorded by the numerical frontier receipt")
string(LENGTH "${AGENT_MEMORY_NUMERICAL_FRONTIER_EXPECTED_PR_HEAD_SHA}" agent_memory_numerical_frontier_expected_head_length)
if(NOT agent_memory_numerical_frontier_expected_head_length EQUAL 40 OR
   NOT "${AGENT_MEMORY_NUMERICAL_FRONTIER_EXPECTED_PR_HEAD_SHA}" MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR
        "AGENT_MEMORY_NUMERICAL_FRONTIER_EXPECTED_PR_HEAD_SHA must be a 40-character lowercase Git SHA")
endif()
target_compile_definitions(agent-memory-exact-vector-numerical-frontier
    PRIVATE
        AGENT_MEMORY_NUMERICAL_FRONTIER_SOURCE_COMMIT="${agent_memory_numerical_frontier_source_commit}"
        AGENT_MEMORY_NUMERICAL_FRONTIER_CHECKOUT_SHA="${agent_memory_numerical_frontier_source_commit}"
        AGENT_MEMORY_NUMERICAL_FRONTIER_EXPECTED_PR_HEAD_SHA="${AGENT_MEMORY_NUMERICAL_FRONTIER_EXPECTED_PR_HEAD_SHA}"
        AGENT_MEMORY_NUMERICAL_FRONTIER_COMPILER_ID="${CMAKE_CXX_COMPILER_ID}"
        AGENT_MEMORY_NUMERICAL_FRONTIER_COMPILER_VERSION="${CMAKE_CXX_COMPILER_VERSION}"
        AGENT_MEMORY_NUMERICAL_FRONTIER_BUILD_CONFIGURATION="${CMAKE_BUILD_TYPE}"
        AGENT_MEMORY_NUMERICAL_FRONTIER_SYSTEM_PROCESSOR="${CMAKE_SYSTEM_PROCESSOR}"
)

add_executable(agent-memory-autoencoder-eval
    autoencoder_evaluation.cpp
)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(agent_memory_production_reranker_generated "${CMAKE_CURRENT_BINARY_DIR}/production-reranker-variants")
execute_process(
    COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/generate-production-reranker-variants.py"
        --output-dir "${agent_memory_production_reranker_generated}"
    COMMAND_ERROR_IS_FATAL ANY
)
add_executable(agent-memory-production-reranker-admission
    production_reranker_admission.cpp
    "${agent_memory_production_reranker_generated}/LinearResearchHybridRetrievalEngine.cpp"
    "${agent_memory_production_reranker_generated}/SortedResearchHybridRetrievalEngine.cpp"
    "${agent_memory_production_reranker_generated}/HashResearchHybridRetrievalEngine.cpp"
    "${agent_memory_production_reranker_generated}/ProfiledLinearResearchHybridRetrievalEngine.cpp"
    "${agent_memory_production_reranker_generated}/ProfiledSortedResearchHybridRetrievalEngine.cpp"
    "${agent_memory_production_reranker_generated}/ProfiledHashResearchHybridRetrievalEngine.cpp"
)
target_include_directories(agent-memory-production-reranker-admission PRIVATE
    "${agent_memory_production_reranker_generated}" "${CMAKE_CURRENT_SOURCE_DIR}")
foreach(variant IN ITEMS Linear Sorted Hash ProfiledLinear ProfiledSorted ProfiledHash)
    file(SHA256 "${agent_memory_production_reranker_generated}/${variant}ResearchHybridRetrievalEngine.cpp"
        agent_memory_production_reranker_${variant}_sha256)
    target_compile_definitions(agent-memory-production-reranker-admission PRIVATE
        AGENT_MEMORY_PRODUCTION_RERANKER_${variant}_SHA256="${agent_memory_production_reranker_${variant}_sha256}")
endforeach()

execute_process(
    COMMAND git -C "${PROJECT_SOURCE_DIR}" rev-parse HEAD
    RESULT_VARIABLE agent_memory_production_reranker_git_result
    OUTPUT_VARIABLE agent_memory_production_reranker_source_commit
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
string(LENGTH "${agent_memory_production_reranker_source_commit}" agent_memory_production_reranker_source_length)
if(NOT agent_memory_production_reranker_git_result EQUAL 0
   OR NOT agent_memory_production_reranker_source_length EQUAL 40
   OR NOT "${agent_memory_production_reranker_source_commit}" MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Production-shaped reranker admission requires a pinned source Git SHA")
endif()
execute_process(
    COMMAND git -C "${PROJECT_SOURCE_DIR}" status --porcelain
    RESULT_VARIABLE agent_memory_production_reranker_status_result
    OUTPUT_VARIABLE agent_memory_production_reranker_status
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
set(agent_memory_production_reranker_source_clean 0)
if(agent_memory_production_reranker_status_result EQUAL 0
   AND "${agent_memory_production_reranker_status}" STREQUAL "")
    set(agent_memory_production_reranker_source_clean 1)
endif()
set(AGENT_MEMORY_PRODUCTION_RERANKER_EXPECTED_PR_HEAD_SHA "unconfigured"
    CACHE STRING "Expected pull-request HEAD for the production-shaped reranker receipt")
set(agent_memory_production_reranker_manifest_text "")
foreach(agent_memory_production_reranker_source IN ITEMS
    "${PROJECT_SOURCE_DIR}/tools/agent-memory-bench/production_reranker_admission.cpp"
    "${PROJECT_SOURCE_DIR}/tools/agent-memory-bench/CMakeLists.txt"
    "${PROJECT_SOURCE_DIR}/tools/agent-memory-bench/RerankerResearchProfile.hpp"
    "${PROJECT_SOURCE_DIR}/tools/agent-memory-bench/generate-production-reranker-variants.py"
    "${PROJECT_SOURCE_DIR}/tools/agent-memory-bench/validate-production-reranker-admission.py"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/retrieval/HybridRetrievalEngine.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/retrieval/HybridRetrievalEngine.hpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/lexical/IReranker.hpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/lexical/ILexicalIndex.hpp"
)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${agent_memory_production_reranker_source}")
    file(SHA256 "${agent_memory_production_reranker_source}" agent_memory_production_reranker_file_sha256)
    file(RELATIVE_PATH agent_memory_production_reranker_source_relative
        "${PROJECT_SOURCE_DIR}" "${agent_memory_production_reranker_source}")
    string(APPEND agent_memory_production_reranker_manifest_text
        "${agent_memory_production_reranker_source_relative}:${agent_memory_production_reranker_file_sha256}\n")
endforeach()
string(SHA256 agent_memory_production_reranker_source_manifest_sha256
    "${agent_memory_production_reranker_manifest_text}")
string(SHA256 agent_memory_production_reranker_fixture_sha256
    "candidate_counts=10,50,100,500,1000,2000;metadata_widths=2,8,32;warmups=2;repeats=12;orders=all-six-permutations;variants=linear_scan,sorted_identity_index,hash_identity_index;profile_warmups=1;profile_repeats=3;sorted_input_width=8;negative_counts=10,100,2000;negative_widths=2,32;negative_mutations=all_repeated_ids,late_duplicate_id")
target_compile_definitions(agent-memory-production-reranker-admission
    PRIVATE
        AGENT_MEMORY_PRODUCTION_RERANKER_SOURCE_COMMIT="${agent_memory_production_reranker_source_commit}"
        AGENT_MEMORY_PRODUCTION_RERANKER_SOURCE_WORKTREE_CLEAN=${agent_memory_production_reranker_source_clean}
        AGENT_MEMORY_PRODUCTION_RERANKER_EXPECTED_PR_HEAD_SHA="${AGENT_MEMORY_PRODUCTION_RERANKER_EXPECTED_PR_HEAD_SHA}"
        AGENT_MEMORY_PRODUCTION_RERANKER_SOURCE_MANIFEST_SHA256="${agent_memory_production_reranker_source_manifest_sha256}"
        AGENT_MEMORY_PRODUCTION_RERANKER_FIXTURE_SHA256="${agent_memory_production_reranker_fixture_sha256}"
)
target_link_libraries(agent-memory-production-reranker-admission
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

add_executable(agent-memory-exact-selection-benchmark
    exact_selection_benchmark.cpp
)

execute_process(
    COMMAND git -C "${PROJECT_SOURCE_DIR}" rev-parse HEAD
    RESULT_VARIABLE agent_memory_exact_selection_git_result
    OUTPUT_VARIABLE agent_memory_exact_selection_source_commit
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
string(LENGTH "${agent_memory_exact_selection_source_commit}" agent_memory_exact_selection_source_length)
if(NOT agent_memory_exact_selection_git_result EQUAL 0
   OR NOT agent_memory_exact_selection_source_length EQUAL 40
   OR NOT "${agent_memory_exact_selection_source_commit}" MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Exact selection benchmark requires a pinned source Git SHA")
endif()
target_compile_definitions(agent-memory-exact-selection-benchmark
    PRIVATE
        AGENT_MEMORY_EXACT_SELECTION_SOURCE_COMMIT="${agent_memory_exact_selection_source_commit}"
)
target_link_libraries(agent-memory-exact-selection-benchmark
    PRIVATE
        agent_memory::json
)
add_executable(agent-memory-reranker-admission-scaling
    reranker_admission_scaling.cpp
)

execute_process(
    COMMAND git -C "${PROJECT_SOURCE_DIR}" rev-parse HEAD
    RESULT_VARIABLE agent_memory_reranker_admission_git_result
    OUTPUT_VARIABLE agent_memory_reranker_admission_source_commit
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
string(LENGTH "${agent_memory_reranker_admission_source_commit}" agent_memory_reranker_admission_source_length)
if(NOT agent_memory_reranker_admission_git_result EQUAL 0
   OR NOT agent_memory_reranker_admission_source_length EQUAL 40
   OR NOT "${agent_memory_reranker_admission_source_commit}" MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Reranker admission scaling requires a pinned source Git SHA")
endif()
set(AGENT_MEMORY_RERANKER_ADMISSION_EXPECTED_PR_HEAD_SHA "unconfigured"
    CACHE STRING "Expected pull-request HEAD for the reranker receipt")
set(agent_memory_reranker_admission_manifest_text "")
foreach(agent_memory_reranker_admission_source IN ITEMS
    "${PROJECT_SOURCE_DIR}/tools/agent-memory-bench/reranker_admission_scaling.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/retrieval/HybridRetrievalEngine.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/retrieval/HybridRetrievalEngine.hpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/lexical/IReranker.hpp"
)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${agent_memory_reranker_admission_source}")
    file(SHA256 "${agent_memory_reranker_admission_source}" agent_memory_reranker_admission_file_sha256)
    file(RELATIVE_PATH agent_memory_reranker_admission_source_relative
        "${PROJECT_SOURCE_DIR}" "${agent_memory_reranker_admission_source}")
    string(APPEND agent_memory_reranker_admission_manifest_text
        "${agent_memory_reranker_admission_source_relative}:${agent_memory_reranker_admission_file_sha256}\n")
endforeach()
string(SHA256 agent_memory_reranker_admission_source_manifest_sha256
    "${agent_memory_reranker_admission_manifest_text}")
string(SHA256 agent_memory_reranker_admission_fixture_sha256
    "candidate_counts=10,50,100,500,1000;metadata_widths=2,8,32;repeats=12;warmups=2;orders=all-six-permutations")
target_compile_definitions(agent-memory-reranker-admission-scaling
    PRIVATE
        AGENT_MEMORY_RERANKER_ADMISSION_SOURCE_COMMIT="${agent_memory_reranker_admission_source_commit}"
        AGENT_MEMORY_RERANKER_ADMISSION_PRODUCTION_CONTRACT_COMMIT="c93a7b867cd802e279a4118b07cc177f10322cf3"
        AGENT_MEMORY_RERANKER_ADMISSION_EXPECTED_PR_HEAD_SHA="${AGENT_MEMORY_RERANKER_ADMISSION_EXPECTED_PR_HEAD_SHA}"
        AGENT_MEMORY_RERANKER_ADMISSION_SOURCE_MANIFEST_SHA256="${agent_memory_reranker_admission_source_manifest_sha256}"
        AGENT_MEMORY_RERANKER_ADMISSION_FIXTURE_SHA256="${agent_memory_reranker_admission_fixture_sha256}"
)

target_link_libraries(agent-memory-reranker-admission-scaling
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

function(agent_memory_set_evaluator_source_manifest target)
    set(manifest_text "")
    foreach(source_file IN LISTS ARGN)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source_file}")
        file(SHA256 "${source_file}" source_sha256)
        file(RELATIVE_PATH source_relative_path "${PROJECT_SOURCE_DIR}" "${source_file}")
        string(APPEND manifest_text "${source_relative_path}:${source_sha256}\n")
    endforeach()
    string(SHA256 manifest_sha256 "${manifest_text}")
    target_compile_definitions(${target} PRIVATE
        AGENT_MEMORY_EVALUATOR_SOURCE_MANIFEST_SHA256="${manifest_sha256}"
    )
endfunction()

function(agent_memory_set_evaluator_build_environment target)
    math(EXPR pointer_bits "${CMAKE_SIZEOF_VOID_P} * 8")
    if(CMAKE_CXX_EXTENSIONS)
        set(cxx_extensions 1)
    else()
        set(cxx_extensions 0)
    endif()
    string(SHA256 base_cxx_flags_sha256 "${CMAKE_CXX_FLAGS}")
    if(CMAKE_CONFIGURATION_TYPES)
        set(build_configuration_definition "$<CONFIG>")
        set(active_configuration_flags_definition "")
        foreach(configuration IN LISTS CMAKE_CONFIGURATION_TYPES)
            string(TOUPPER "${configuration}" configuration_uppercase)
            string(SHA256 configuration_flags_sha256
                "${CMAKE_CXX_FLAGS_${configuration_uppercase}}")
            string(APPEND active_configuration_flags_definition
                "$<$<CONFIG:${configuration}>:${configuration_flags_sha256}>")
        endforeach()
    else()
        set(build_configuration_definition "${CMAKE_BUILD_TYPE}")
        if(CMAKE_BUILD_TYPE)
            string(TOUPPER "${CMAKE_BUILD_TYPE}" configuration_uppercase)
            set(active_configuration_flags "${CMAKE_CXX_FLAGS_${configuration_uppercase}}")
        else()
            set(active_configuration_flags "")
        endif()
        string(SHA256 active_configuration_flags_definition "${active_configuration_flags}")
    endif()
    set(build_manifest_text
        "compiler_id:${CMAKE_CXX_COMPILER_ID}\n"
        "compiler_version:${CMAKE_CXX_COMPILER_VERSION}\n"
        "cxx_standard:${CMAKE_CXX_STANDARD}\n"
        "cxx_extensions:${cxx_extensions}\n"
        "generator:${CMAKE_GENERATOR}\n"
        "system_name:${CMAKE_SYSTEM_NAME}\n"
        "system_processor:${CMAKE_SYSTEM_PROCESSOR}\n"
        "pointer_bits:${pointer_bits}\n"
        "base_cxx_flags_sha256:${base_cxx_flags_sha256}\n"
    )
    string(SHA256 build_manifest_sha256 "${build_manifest_text}")
    target_compile_definitions(${target} PRIVATE
        AGENT_MEMORY_EVALUATOR_CONFIGURED_ENVIRONMENT_SHA256="${build_manifest_sha256}"
        AGENT_MEMORY_EVALUATOR_COMPILER_ID="${CMAKE_CXX_COMPILER_ID}"
        AGENT_MEMORY_EVALUATOR_COMPILER_VERSION="${CMAKE_CXX_COMPILER_VERSION}"
        AGENT_MEMORY_EVALUATOR_CXX_STANDARD=${CMAKE_CXX_STANDARD}
        AGENT_MEMORY_EVALUATOR_CXX_EXTENSIONS=${cxx_extensions}
        AGENT_MEMORY_EVALUATOR_GENERATOR="${CMAKE_GENERATOR}"
        AGENT_MEMORY_EVALUATOR_BUILD_CONFIGURATION="${build_configuration_definition}"
        AGENT_MEMORY_EVALUATOR_SYSTEM_NAME="${CMAKE_SYSTEM_NAME}"
        AGENT_MEMORY_EVALUATOR_SYSTEM_PROCESSOR="${CMAKE_SYSTEM_PROCESSOR}"
        AGENT_MEMORY_EVALUATOR_POINTER_BITS=${pointer_bits}
        AGENT_MEMORY_EVALUATOR_BASE_CXX_FLAGS_SHA256="${base_cxx_flags_sha256}"
        AGENT_MEMORY_EVALUATOR_ACTIVE_CONFIGURATION_FLAGS_SHA256="${active_configuration_flags_definition}"
    )
endfunction()

agent_memory_set_evaluator_source_manifest(agent-memory-exact-vector-index-decision
    "${CMAKE_CURRENT_SOURCE_DIR}/exact_vector_index_decision.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/ExactVectorIndex.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/ExactVectorIndex.hpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/VectorSimilarityComputer.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/VectorSimilarityComputer.hpp"
)
agent_memory_set_evaluator_build_environment(agent-memory-exact-vector-index-decision)
execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    OUTPUT_VARIABLE r5_checkout_sha OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/exact_vector_index_decision.cpp" r5_runner_sha)
file(SHA256 "${PROJECT_SOURCE_DIR}/src/agent_memory/index/ExactVectorIndex.cpp" r5_index_sha)
target_compile_definitions(agent-memory-exact-vector-index-decision PRIVATE
    AGENT_MEMORY_R5_CHECKOUT_SHA="${r5_checkout_sha}"
    AGENT_MEMORY_R5_RUNNER_SHA256="${r5_runner_sha}"
    AGENT_MEMORY_R5_INDEX_SHA256="${r5_index_sha}"
)
agent_memory_set_evaluator_build_environment(agent-memory-exact-selection-benchmark)

agent_memory_set_evaluator_source_manifest(agent-memory-autoencoder-eval
    "${CMAKE_CURRENT_SOURCE_DIR}/autoencoder_evaluation.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/eval/AutoencoderBinaryArtifact.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/eval/AutoencoderBinaryEvaluation.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/AsymmetricBinarySignatureScorer.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/eval/Evaluation.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/BinarySignature.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/VectorSimilarityComputer.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/AutoencoderBinaryEncoder.cpp"
)
agent_memory_set_evaluator_build_environment(agent-memory-autoencoder-eval)
agent_memory_set_evaluator_build_environment(agent-memory-production-reranker-admission)

target_link_libraries(agent-memory-autoencoder-eval
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

add_executable(agent-memory-autoencoder-cascade-eval
    autoencoder_cascade_evaluation.cpp
)
agent_memory_set_evaluator_source_manifest(agent-memory-autoencoder-cascade-eval
    "${CMAKE_CURRENT_SOURCE_DIR}/autoencoder_cascade_evaluation.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/eval/AutoencoderBinaryArtifact.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/eval/AutoencoderBinaryEvaluation.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/eval/Evaluation.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/AsymmetricBinarySignatureScorer.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/BinarySignature.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/VectorSimilarityComputer.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/AutoencoderBinaryEncoder.cpp"
)
agent_memory_set_evaluator_build_environment(agent-memory-autoencoder-cascade-eval)
target_link_libraries(agent-memory-autoencoder-cascade-eval
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

add_executable(agent-memory-standard-binary-eval
    standard_binary_encoder_evaluation.cpp
)

agent_memory_set_evaluator_source_manifest(agent-memory-standard-binary-eval
    "${CMAKE_CURRENT_SOURCE_DIR}/standard_binary_encoder_evaluation.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/eval/AutoencoderBinaryArtifact.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/eval/Evaluation.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/BinarySignature.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/VectorSimilarityComputer.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/CoordinateSignBinaryEncoder.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/ItqRotationBinaryEncoder.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/LearnedProjectionBinaryEncoder.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/PcaProjectionBinaryEncoder.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/RandomizedHadamardBinaryEncoder.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/RandomHyperplaneBinaryEncoder.cpp"
)
agent_memory_set_evaluator_build_environment(agent-memory-standard-binary-eval)

target_link_libraries(agent-memory-standard-binary-eval
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

if(WIN32)
    target_link_libraries(agent-memory-bench PRIVATE Psapi)
endif()

add_executable(agent-memory-hamming-hot-path-bench
    hamming_hot_path.cpp
)

target_link_libraries(agent-memory-hamming-hot-path-bench
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

if(AGENT_MEMORY_BUILD_MULTIPROBE_DEDUP_RESEARCH)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(Threads REQUIRED)
set(agent_memory_mp_generated "${CMAKE_CURRENT_BINARY_DIR}/multiprobe-dedup-generated")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/generate-multiprobe-dedup.py"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/MultiProbeHammingIndex.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/MultiProbeHammingIndex.hpp")
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/generate-multiprobe-dedup.py"
        --output-dir "${agent_memory_mp_generated}"
    COMMAND_ERROR_IS_FATAL ANY)
get_target_property(agent_memory_mp_release_ipo agent_memory INTERPROCEDURAL_OPTIMIZATION_RELEASE)
if(agent_memory_mp_release_ipo MATCHES "-NOTFOUND$")
    get_target_property(agent_memory_mp_release_ipo agent_memory INTERPROCEDURAL_OPTIMIZATION)
endif()
if(agent_memory_mp_release_ipo)
    message(FATAL_ERROR "Source-bound MultiProbe comparison requires the non-LTO production call boundary")
endif()
get_target_property(agent_memory_mp_unity agent_memory UNITY_BUILD)
if(agent_memory_mp_unity)
    message(FATAL_ERROR "Source-bound MultiProbe comparison requires separate production translation units")
endif()
foreach(agent_memory_mp_target IN ITEMS agent-memory-multiprobe-dedup agent-memory-multiprobe-dedup-diagnostic)
    add_executable(${agent_memory_mp_target}
        multiprobe_dedup.cpp
        "${agent_memory_mp_generated}/DenseResearchMultiProbe.cpp"
        "${agent_memory_mp_generated}/SparseResearchMultiProbe.cpp"
        "${agent_memory_mp_generated}/CompactResearchMultiProbe.cpp")
    target_compile_features(${agent_memory_mp_target} PRIVATE cxx_std_17)
    set_property(TARGET ${agent_memory_mp_target} PROPERTY INTERPROCEDURAL_OPTIMIZATION FALSE)
    set_property(TARGET ${agent_memory_mp_target} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE FALSE)
    set_property(TARGET ${agent_memory_mp_target} PROPERTY UNITY_BUILD FALSE)
    target_include_directories(${agent_memory_mp_target} PRIVATE
        "${agent_memory_mp_generated}" "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(${agent_memory_mp_target} PRIVATE
        AGENT_MEMORY_MP_COMPILER_ID="${CMAKE_CXX_COMPILER_ID}"
        AGENT_MEMORY_MP_COMPILER_VERSION="${CMAKE_CXX_COMPILER_VERSION}")
    target_link_libraries(${agent_memory_mp_target} PRIVATE agent_memory::agent_memory agent_memory::json Threads::Threads)
endforeach()
target_compile_definitions(agent-memory-multiprobe-dedup-diagnostic PRIVATE AGENT_MEMORY_MP_DIAGNOSTIC=1)
endif()

add_executable(agent-memory-mih-native-hot-path
    mih_native_hot_path.cpp
)

agent_memory_set_evaluator_source_manifest(agent-memory-mih-native-hot-path
    "${CMAKE_CURRENT_SOURCE_DIR}/mih_native_hot_path.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/materialize-mih-storage-input.py"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/VectorSimilarityComputer.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/BinarySignature.cpp"
)
agent_memory_set_evaluator_build_environment(agent-memory-mih-native-hot-path)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/mih_native_hot_path.cpp" agent_memory_native_hot_path_source_sha256)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/materialize-mih-storage-input.py" agent_memory_native_hot_path_materializer_source_sha256)
file(SHA256 "${PROJECT_SOURCE_DIR}/src/agent_memory/index/VectorSimilarityComputer.cpp" agent_memory_native_hot_path_vector_similarity_source_sha256)
file(SHA256 "${PROJECT_SOURCE_DIR}/src/agent_memory/index/BinarySignature.cpp" agent_memory_native_hot_path_binary_signature_source_sha256)
target_compile_definitions(agent-memory-mih-native-hot-path
    PRIVATE
        AGENT_MEMORY_NATIVE_HOT_PATH_SOURCE_SHA256="${agent_memory_native_hot_path_source_sha256}"
        AGENT_MEMORY_NATIVE_HOT_PATH_MATERIALIZER_SOURCE_SHA256="${agent_memory_native_hot_path_materializer_source_sha256}"
        AGENT_MEMORY_NATIVE_HOT_PATH_VECTOR_SIMILARITY_SOURCE_SHA256="${agent_memory_native_hot_path_vector_similarity_source_sha256}"
        AGENT_MEMORY_NATIVE_HOT_PATH_BINARY_SIGNATURE_SOURCE_SHA256="${agent_memory_native_hot_path_binary_signature_source_sha256}"
)

target_link_libraries(agent-memory-mih-native-hot-path
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

add_executable(agent-memory-native-centroid-routing-scan
    native_centroid_routing_scan.cpp
)

target_link_libraries(agent-memory-native-centroid-routing-scan
    PRIVATE
        agent_memory::json
)

add_executable(agent-memory-native-thq-ivf-bakeoff
    native_thq_ivf_bakeoff.cpp
)
target_link_libraries(agent-memory-native-thq-ivf-bakeoff
    PRIVATE
        agent_memory::json
)

add_executable(agent-memory-mih-native-sparse-arbitrary-m
    mih_native_sparse_arbitrary_m.cpp
)

agent_memory_set_evaluator_source_manifest(agent-memory-mih-native-sparse-arbitrary-m
    "${CMAKE_CURRENT_SOURCE_DIR}/mih_native_sparse_arbitrary_m.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/materialize-mih-storage-input.py"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/VectorSimilarityComputer.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/index/BinarySignature.cpp"
)
agent_memory_set_evaluator_build_environment(agent-memory-mih-native-sparse-arbitrary-m)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/mih_native_sparse_arbitrary_m.cpp" agent_memory_native_sparse_arbitrary_m_source_sha256)
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/materialize-mih-storage-input.py" agent_memory_native_sparse_arbitrary_m_materializer_source_sha256)
file(SHA256 "${PROJECT_SOURCE_DIR}/src/agent_memory/index/VectorSimilarityComputer.cpp" agent_memory_native_sparse_arbitrary_m_vector_similarity_source_sha256)
file(SHA256 "${PROJECT_SOURCE_DIR}/src/agent_memory/index/BinarySignature.cpp" agent_memory_native_sparse_arbitrary_m_binary_signature_source_sha256)
target_compile_definitions(agent-memory-mih-native-sparse-arbitrary-m
    PRIVATE
        AGENT_MEMORY_NATIVE_SPARSE_ARBITRARY_M_SOURCE_SHA256="${agent_memory_native_sparse_arbitrary_m_source_sha256}"
        AGENT_MEMORY_NATIVE_SPARSE_ARBITRARY_M_MATERIALIZER_SOURCE_SHA256="${agent_memory_native_sparse_arbitrary_m_materializer_source_sha256}"
        AGENT_MEMORY_NATIVE_SPARSE_ARBITRARY_M_VECTOR_SIMILARITY_SOURCE_SHA256="${agent_memory_native_sparse_arbitrary_m_vector_similarity_source_sha256}"
        AGENT_MEMORY_NATIVE_SPARSE_ARBITRARY_M_BINARY_SIGNATURE_SOURCE_SHA256="${agent_memory_native_sparse_arbitrary_m_binary_signature_source_sha256}"
)

target_link_libraries(agent-memory-mih-native-sparse-arbitrary-m
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

if(AGENT_MEMORY_ENABLE_HNSW_BENCHMARK)
    if(NOT EXISTS "${PROJECT_SOURCE_DIR}/external/hnswlib/hnswlib/hnswlib.h")
        message(FATAL_ERROR
            "AGENT_MEMORY_ENABLE_HNSW_BENCHMARK requires external/hnswlib")
    endif()
    execute_process(
        COMMAND git -C "${PROJECT_SOURCE_DIR}/external/hnswlib" rev-parse HEAD
        RESULT_VARIABLE agent_memory_hnswlib_revision_result
        OUTPUT_VARIABLE agent_memory_hnswlib_revision
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    string(LENGTH "${agent_memory_hnswlib_revision}" agent_memory_hnswlib_revision_length)
    if(NOT agent_memory_hnswlib_revision_result EQUAL 0 OR
       NOT agent_memory_hnswlib_revision MATCHES "^[0-9a-f]+$" OR
       NOT agent_memory_hnswlib_revision_length EQUAL 40)
        message(FATAL_ERROR
            "AGENT_MEMORY_ENABLE_HNSW_BENCHMARK requires a pinned hnswlib Git revision")
    endif()
    add_executable(agent-memory-native-centroid-routing
        native_centroid_routing.cpp
    )
    target_link_libraries(agent-memory-native-centroid-routing
        PRIVATE
            agent_memory::json
    )
    target_include_directories(agent-memory-mih-native-sparse-arbitrary-m
        PRIVATE
            "${PROJECT_SOURCE_DIR}/external/hnswlib"
    )
    target_include_directories(agent-memory-native-centroid-routing
        PRIVATE
            "${PROJECT_SOURCE_DIR}/external/hnswlib"
    )
    target_compile_definitions(agent-memory-mih-native-sparse-arbitrary-m
        PRIVATE
            AGENT_MEMORY_ENABLE_HNSW_BENCHMARK=1
            AGENT_MEMORY_HNSWLIB_REVISION="${agent_memory_hnswlib_revision}"
    )
    target_compile_definitions(agent-memory-native-centroid-routing
        PRIVATE
            AGENT_MEMORY_HNSWLIB_REVISION="${agent_memory_hnswlib_revision}"
    )
endif()

if(AGENT_MEMORY_ENABLE_MDBX)
    set(agent_memory_storage_provenance_authoritative 0)
    set(agent_memory_storage_provenance_reason "non_pinned_dependency_resolution")
    set(agent_memory_libmdbx_revision "unavailable")
    set(agent_memory_mdbx_containers_revision "unavailable")
    if(AGENT_MEMORY_MDBX_DEPS_MODE STREQUAL "BUNDLED"
       AND "${AGENT_MEMORY_MDBX_CONTAINERS_SOURCE_DIR}" STREQUAL ""
       AND EXISTS "${PROJECT_SOURCE_DIR}/external/libmdbx/.git"
       AND EXISTS "${PROJECT_SOURCE_DIR}/external/mdbx-containers/.git")
        find_program(agent_memory_storage_git_executable git)
        if(agent_memory_storage_git_executable)
            execute_process(
                COMMAND ${agent_memory_storage_git_executable} -C ${PROJECT_SOURCE_DIR}/external/libmdbx rev-parse HEAD
                OUTPUT_VARIABLE agent_memory_libmdbx_revision
                OUTPUT_STRIP_TRAILING_WHITESPACE
                RESULT_VARIABLE agent_memory_libmdbx_revision_result
                ERROR_QUIET
            )
            execute_process(
                COMMAND ${agent_memory_storage_git_executable} -C ${PROJECT_SOURCE_DIR}/external/mdbx-containers rev-parse HEAD
                OUTPUT_VARIABLE agent_memory_mdbx_containers_revision
                OUTPUT_STRIP_TRAILING_WHITESPACE
                RESULT_VARIABLE agent_memory_mdbx_containers_revision_result
                ERROR_QUIET
            )
            execute_process(
                COMMAND ${agent_memory_storage_git_executable} -C ${PROJECT_SOURCE_DIR} rev-parse HEAD:external/libmdbx
                OUTPUT_VARIABLE agent_memory_pinned_libmdbx_revision
                OUTPUT_STRIP_TRAILING_WHITESPACE
                RESULT_VARIABLE agent_memory_pinned_libmdbx_revision_result
                ERROR_QUIET
            )
            execute_process(
                COMMAND ${agent_memory_storage_git_executable} -C ${PROJECT_SOURCE_DIR} rev-parse HEAD:external/mdbx-containers
                OUTPUT_VARIABLE agent_memory_pinned_mdbx_containers_revision
                OUTPUT_STRIP_TRAILING_WHITESPACE
                RESULT_VARIABLE agent_memory_pinned_mdbx_containers_revision_result
                ERROR_QUIET
            )
            execute_process(
                COMMAND ${agent_memory_storage_git_executable} -C ${PROJECT_SOURCE_DIR}/external/libmdbx diff --quiet
                RESULT_VARIABLE agent_memory_libmdbx_worktree_clean_result
                ERROR_QUIET
            )
            execute_process(
                COMMAND ${agent_memory_storage_git_executable} -C ${PROJECT_SOURCE_DIR}/external/libmdbx diff --cached --quiet
                RESULT_VARIABLE agent_memory_libmdbx_index_clean_result
                ERROR_QUIET
            )
            execute_process(
                COMMAND ${agent_memory_storage_git_executable} -C ${PROJECT_SOURCE_DIR}/external/mdbx-containers diff --quiet
                RESULT_VARIABLE agent_memory_mdbx_containers_worktree_clean_result
                ERROR_QUIET
            )
            execute_process(
                COMMAND ${agent_memory_storage_git_executable} -C ${PROJECT_SOURCE_DIR}/external/mdbx-containers diff --cached --quiet
                RESULT_VARIABLE agent_memory_mdbx_containers_index_clean_result
                ERROR_QUIET
            )
            if(agent_memory_libmdbx_revision_result EQUAL 0
               AND agent_memory_mdbx_containers_revision_result EQUAL 0
               AND agent_memory_pinned_libmdbx_revision_result EQUAL 0
               AND agent_memory_pinned_mdbx_containers_revision_result EQUAL 0
               AND agent_memory_libmdbx_worktree_clean_result EQUAL 0
               AND agent_memory_libmdbx_index_clean_result EQUAL 0
               AND agent_memory_mdbx_containers_worktree_clean_result EQUAL 0
               AND agent_memory_mdbx_containers_index_clean_result EQUAL 0
               AND agent_memory_libmdbx_revision STREQUAL agent_memory_pinned_libmdbx_revision
               AND agent_memory_mdbx_containers_revision STREQUAL agent_memory_pinned_mdbx_containers_revision)
                set(agent_memory_storage_provenance_authoritative 1)
                set(agent_memory_storage_provenance_reason "repository_pinned_external_submodules")
            endif()
        endif()
    endif()
    add_executable(agent-memory-mih-storage-bench
        mih_storage_benchmark.cpp
    )
    agent_memory_set_evaluator_source_manifest(agent-memory-mih-storage-bench
        "${CMAKE_CURRENT_SOURCE_DIR}/mih_storage_benchmark.cpp"
    )
    agent_memory_set_evaluator_build_environment(agent-memory-mih-storage-bench)
    target_compile_definitions(agent-memory-mih-storage-bench
        PRIVATE
            AGENT_MEMORY_LIBMDBX_REVISION="${agent_memory_libmdbx_revision}"
            AGENT_MEMORY_MDBX_CONTAINERS_REVISION="${agent_memory_mdbx_containers_revision}"
            AGENT_MEMORY_STORAGE_PROVENANCE_AUTHORITATIVE=${agent_memory_storage_provenance_authoritative}
            AGENT_MEMORY_STORAGE_PROVENANCE_REASON="${agent_memory_storage_provenance_reason}"
    )
    target_link_libraries(agent-memory-mih-storage-bench
        PRIVATE
            agent_memory::agent_memory
            agent_memory::json
            mdbx_containers::mdbx_containers
    )
    add_executable(agent-memory-neuroute-native-mdbx-cost
        neuroute_native_mdbx_cost.cpp
    )
    agent_memory_set_evaluator_source_manifest(agent-memory-neuroute-native-mdbx-cost
        "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_native_mdbx_cost.cpp"
        "${PROJECT_SOURCE_DIR}/src/agent_memory/index/BinarySignature.cpp"
    )
    agent_memory_set_evaluator_build_environment(agent-memory-neuroute-native-mdbx-cost)
    target_compile_definitions(agent-memory-neuroute-native-mdbx-cost
        PRIVATE
            AGENT_MEMORY_LIBMDBX_REVISION="${agent_memory_libmdbx_revision}"
            AGENT_MEMORY_MDBX_CONTAINERS_REVISION="${agent_memory_mdbx_containers_revision}"
            AGENT_MEMORY_STORAGE_PROVENANCE_AUTHORITATIVE=${agent_memory_storage_provenance_authoritative}
            AGENT_MEMORY_STORAGE_PROVENANCE_REASON="${agent_memory_storage_provenance_reason}"
    )
    target_link_libraries(agent-memory-neuroute-native-mdbx-cost
        PRIVATE
            agent_memory::agent_memory
            agent_memory::json
            mdbx_containers::mdbx_containers
    )
    add_executable(agent-memory-native-thq-mdbx-serving
        native-thq-mdbx-serving.cpp
    )
    agent_memory_set_evaluator_source_manifest(agent-memory-native-thq-mdbx-serving
        "${CMAKE_CURRENT_SOURCE_DIR}/native-thq-mdbx-serving.cpp"
    )
    agent_memory_set_evaluator_build_environment(agent-memory-native-thq-mdbx-serving)
    target_link_libraries(agent-memory-native-thq-mdbx-serving
        PRIVATE
            mdbx_containers::mdbx_containers
    )
    add_executable(agent-memory-mdbx-finalist-harness
        mdbx_finalist_harness.cpp
    )
    agent_memory_set_evaluator_source_manifest(agent-memory-mdbx-finalist-harness
        "${CMAKE_CURRENT_SOURCE_DIR}/mdbx_finalist_harness.cpp"
    )
    agent_memory_set_evaluator_build_environment(agent-memory-mdbx-finalist-harness)
    target_link_libraries(agent-memory-mdbx-finalist-harness
        PRIVATE
            agent_memory::json
            mdbx_containers::mdbx_containers
    )
endif()

add_executable(agent-memory-neuroute-exact-e5-rerank
    neuroute_exact_e5_rerank.cpp
)
agent_memory_set_evaluator_source_manifest(agent-memory-neuroute-exact-e5-rerank
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_exact_e5_rerank.cpp"
)
agent_memory_set_evaluator_build_environment(agent-memory-neuroute-exact-e5-rerank)
target_link_libraries(agent-memory-neuroute-exact-e5-rerank
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

add_executable(agent-memory-neuroute-final-representation
    neuroute_final_representation.cpp
)

add_executable(agent-memory-neuroute-int6-codec neuroute_int6_codec.cpp)
agent_memory_set_evaluator_source_manifest(agent-memory-neuroute-int6-codec
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_int6_codec.cpp")
agent_memory_set_evaluator_build_environment(agent-memory-neuroute-int6-codec)
target_link_libraries(agent-memory-neuroute-int6-codec PRIVATE agent_memory::agent_memory agent_memory::json)

set(AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP 0)
set(AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP_AVX2 0)
set(AGENT_MEMORY_NEUROUTE_FINAL_CODEC_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_final_codec.cpp")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i[3-6]86)$"
        AND EXISTS "${PROJECT_SOURCE_DIR}/external/simdcomp/src/simdbitpacking.c")
    add_library(agent_memory_neuroute_simdcomp STATIC
        "${PROJECT_SOURCE_DIR}/external/simdcomp/src/simdbitpacking.c")
    set_source_files_properties(
        "${PROJECT_SOURCE_DIR}/external/simdcomp/src/simdbitpacking.c"
        PROPERTIES LANGUAGE CXX)
    target_include_directories(agent_memory_neuroute_simdcomp PUBLIC
        "${PROJECT_SOURCE_DIR}/external/simdcomp/include")
    target_compile_features(agent_memory_neuroute_simdcomp PRIVATE cxx_std_17)
    if(NOT MSVC)
        target_compile_options(agent_memory_neuroute_simdcomp PRIVATE -msse2)
    endif()
    if(AGENT_MEMORY_NEUROUTE_ENABLE_AVX2
            AND EXISTS "${PROJECT_SOURCE_DIR}/external/simdcomp/src/avxbitpacking.c")
        target_sources(agent_memory_neuroute_simdcomp PRIVATE
            "${PROJECT_SOURCE_DIR}/external/simdcomp/src/avxbitpacking.c"
            "${PROJECT_SOURCE_DIR}/external/simdcomp/src/simdcomputil.c")
        set_source_files_properties(
            "${PROJECT_SOURCE_DIR}/external/simdcomp/src/avxbitpacking.c"
            "${PROJECT_SOURCE_DIR}/external/simdcomp/src/simdcomputil.c"
            PROPERTIES LANGUAGE CXX)
        if(MSVC)
            set_source_files_properties(
                "${PROJECT_SOURCE_DIR}/external/simdcomp/src/avxbitpacking.c"
                PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
        else()
            set_source_files_properties(
                "${PROJECT_SOURCE_DIR}/external/simdcomp/src/avxbitpacking.c"
                PROPERTIES COMPILE_OPTIONS "-mavx2")
        endif()
        set(AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP_AVX2 1)
        list(APPEND AGENT_MEMORY_NEUROUTE_FINAL_CODEC_SOURCES
            "${PROJECT_SOURCE_DIR}/external/simdcomp/src/avxbitpacking.c"
            "${PROJECT_SOURCE_DIR}/external/simdcomp/src/simdcomputil.c"
            "${PROJECT_SOURCE_DIR}/external/simdcomp/include/avxbitpacking.h"
            "${PROJECT_SOURCE_DIR}/external/simdcomp/include/simdcomputil.h")
    endif()
    set(AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP 1)
    list(APPEND AGENT_MEMORY_NEUROUTE_FINAL_CODEC_SOURCES
        "${PROJECT_SOURCE_DIR}/external/simdcomp/src/simdbitpacking.c"
        "${PROJECT_SOURCE_DIR}/external/simdcomp/include/simdbitpacking.h")
endif()

add_executable(agent-memory-neuroute-final-codec neuroute_final_codec.cpp)
target_compile_definitions(agent-memory-neuroute-final-codec PRIVATE
    AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP=${AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP})
target_link_libraries(agent-memory-neuroute-final-codec PRIVATE
    agent_memory::agent_memory agent_memory::json)
if(TARGET agent_memory_neuroute_simdcomp)
    target_link_libraries(agent-memory-neuroute-final-codec PRIVATE
        agent_memory_neuroute_simdcomp)
endif()
agent_memory_set_evaluator_source_manifest(agent-memory-neuroute-final-codec
    ${AGENT_MEMORY_NEUROUTE_FINAL_CODEC_SOURCES})
agent_memory_set_evaluator_build_environment(agent-memory-neuroute-final-codec)

add_executable(agent-memory-neuroute-full-corpus-codec
    neuroute_full_corpus_codec.cpp)
target_compile_definitions(agent-memory-neuroute-full-corpus-codec PRIVATE
    AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP=${AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP})
target_link_libraries(agent-memory-neuroute-full-corpus-codec PRIVATE
    agent_memory::agent_memory agent_memory::json)
if(TARGET agent_memory_neuroute_simdcomp)
    target_link_libraries(agent-memory-neuroute-full-corpus-codec PRIVATE
        agent_memory_neuroute_simdcomp)
endif()
if(WIN32)
    target_link_libraries(agent-memory-neuroute-full-corpus-codec PRIVATE Psapi)
endif()
agent_memory_set_evaluator_source_manifest(agent-memory-neuroute-full-corpus-codec
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_full_corpus_codec.cpp"
    ${AGENT_MEMORY_NEUROUTE_FINAL_CODEC_SOURCES})
agent_memory_set_evaluator_build_environment(agent-memory-neuroute-full-corpus-codec)

add_executable(agent-memory-neuroute-r4-representative-codec
    neuroute_r4_representative_codec.cpp)
target_compile_definitions(agent-memory-neuroute-r4-representative-codec PRIVATE
    AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP=${AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP})
target_link_libraries(agent-memory-neuroute-r4-representative-codec PRIVATE
    agent_memory::agent_memory agent_memory::json)
if(TARGET agent_memory_neuroute_simdcomp)
    target_link_libraries(agent-memory-neuroute-r4-representative-codec PRIVATE
        agent_memory_neuroute_simdcomp)
endif()
agent_memory_set_evaluator_source_manifest(agent-memory-neuroute-r4-representative-codec
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_r4_representative_codec.cpp"
    ${AGENT_MEMORY_NEUROUTE_FINAL_CODEC_SOURCES})
agent_memory_set_evaluator_build_environment(agent-memory-neuroute-r4-representative-codec)

add_executable(agent-memory-neuroute-r4-layout-benchmark
    neuroute_r4_layout_benchmark.cpp)
set(AGENT_MEMORY_NEUROUTE_R4_HAS_AVX2 0)
set(AGENT_MEMORY_NEUROUTE_R4_HAS_ZSTD 0)
if(EXISTS "${PROJECT_SOURCE_DIR}/external/zstd/build/cmake/CMakeLists.txt")
    set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
    set(ZSTD_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(ZSTD_BUILD_STATIC ON CACHE BOOL "" FORCE)
    set(ZSTD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(ZSTD_BUILD_CONTRIB OFF CACHE BOOL "" FORCE)
    set(ZSTD_BUILD_DICTBUILDER ON CACHE BOOL "" FORCE)
    add_subdirectory("${PROJECT_SOURCE_DIR}/external/zstd/build/cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/zstd" EXCLUDE_FROM_ALL)
    set(AGENT_MEMORY_NEUROUTE_R4_HAS_ZSTD 1)
endif()
if(AGENT_MEMORY_NEUROUTE_ENABLE_AVX2
        AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i[3-6]86)$")
    set(AGENT_MEMORY_NEUROUTE_R4_HAS_AVX2 1)
    if(MSVC)
        target_compile_options(agent-memory-neuroute-r4-layout-benchmark PRIVATE /arch:AVX2)
    else()
        target_compile_options(agent-memory-neuroute-r4-layout-benchmark PRIVATE -mavx2)
    endif()
endif()
target_compile_definitions(agent-memory-neuroute-r4-layout-benchmark PRIVATE
    AGENT_MEMORY_NEUROUTE_R4_HAS_AVX2=${AGENT_MEMORY_NEUROUTE_R4_HAS_AVX2}
    AGENT_MEMORY_NEUROUTE_R4_HAS_ZSTD=${AGENT_MEMORY_NEUROUTE_R4_HAS_ZSTD}
    AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP_AVX2=${AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP_AVX2}
    AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP=${AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP})
target_link_libraries(agent-memory-neuroute-r4-layout-benchmark PRIVATE
    agent_memory::agent_memory agent_memory::json)
if(TARGET agent_memory_neuroute_simdcomp)
    target_link_libraries(agent-memory-neuroute-r4-layout-benchmark PRIVATE
        agent_memory_neuroute_simdcomp)
endif()
if(TARGET libzstd_static)
    target_link_libraries(agent-memory-neuroute-r4-layout-benchmark PRIVATE
        libzstd_static)
endif()
if(WIN32)
    target_link_libraries(agent-memory-neuroute-r4-layout-benchmark PRIVATE Psapi)
endif()
agent_memory_set_evaluator_source_manifest(agent-memory-neuroute-r4-layout-benchmark
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_r4_layout_benchmark.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_record_codec.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_record_codec.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_record_codec_sse2.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_record_codec_avx2.cpp"
    ${AGENT_MEMORY_NEUROUTE_FINAL_CODEC_SOURCES})
agent_memory_set_evaluator_build_environment(agent-memory-neuroute-r4-layout-benchmark)

# Document-stage codec kernel timing.  The default build is portable; an
# explicit opt-in AVX2 build adds vector kernels and remains separately
# reported from the portable controls.
add_executable(agent-memory-document-codec-native-benchmark
    document_codec_native_benchmark.cpp)
target_compile_features(agent-memory-document-codec-native-benchmark PRIVATE cxx_std_17)
set(AGENT_MEMORY_DOCUMENT_CODEC_HAS_AVX2 0)
if(AGENT_MEMORY_NEUROUTE_ENABLE_AVX2
        AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i[3-6]86)$")
    set(AGENT_MEMORY_DOCUMENT_CODEC_HAS_AVX2 1)
    if(MSVC)
        target_compile_options(agent-memory-document-codec-native-benchmark PRIVATE /arch:AVX2)
    else()
        target_compile_options(agent-memory-document-codec-native-benchmark PRIVATE -mavx2)
    endif()
endif()
target_compile_definitions(agent-memory-document-codec-native-benchmark PRIVATE
    AGENT_MEMORY_DOCUMENT_CODEC_HAS_AVX2=${AGENT_MEMORY_DOCUMENT_CODEC_HAS_AVX2})

add_executable(agent-memory-rthq-native-benchmark
    rthq_native_benchmark.cpp)
target_compile_features(agent-memory-rthq-native-benchmark PRIVATE cxx_std_17)

# Full-corpus THQ/INT8 harness.  The default invocation remains a portable
# scalar correctness/reference control; --production-control enables the
# bounded top-k and AVX2-normalised kernel control.  Neither mode is the R4
# candidate-stream gate or a production latency claim by itself.
add_executable(agent-memory-native-full-corpus-codec-benchmark
    native-full-corpus-codec-benchmark.cpp)
target_compile_features(agent-memory-native-full-corpus-codec-benchmark PRIVATE cxx_std_17)
set(AGENT_MEMORY_NATIVE_FULL_CORPUS_HAS_AVX2 0)
if(AGENT_MEMORY_NEUROUTE_ENABLE_AVX2
        AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i[3-6]86)$")
    set(AGENT_MEMORY_NATIVE_FULL_CORPUS_HAS_AVX2 1)
    if(MSVC)
        target_compile_options(agent-memory-native-full-corpus-codec-benchmark PRIVATE /arch:AVX2)
    else()
        target_compile_options(agent-memory-native-full-corpus-codec-benchmark PRIVATE -mavx2)
    endif()
endif()
target_compile_definitions(agent-memory-native-full-corpus-codec-benchmark PRIVATE
    AGENT_MEMORY_NATIVE_FULL_CORPUS_HAS_AVX2=${AGENT_MEMORY_NATIVE_FULL_CORPUS_HAS_AVX2})
agent_memory_set_evaluator_source_manifest(
    agent-memory-native-full-corpus-codec-benchmark
    "${CMAKE_CURRENT_SOURCE_DIR}/native-full-corpus-codec-benchmark.cpp")
agent_memory_set_evaluator_build_environment(
    agent-memory-native-full-corpus-codec-benchmark)

# Full-corpus TQ1 packed scorer. The payload/materialization and independent
# replay receipts remain external research fixtures; this target only builds
# the native scorer used by that gate.
add_executable(agent-memory-native-tq1-full-benchmark
    native-tq1-full-benchmark.cpp)
target_compile_features(agent-memory-native-tq1-full-benchmark PRIVATE cxx_std_17)
agent_memory_set_evaluator_source_manifest(
    agent-memory-native-tq1-full-benchmark
    "${CMAKE_CURRENT_SOURCE_DIR}/native-tq1-full-benchmark.cpp")
agent_memory_set_evaluator_build_environment(
    agent-memory-native-tq1-full-benchmark)

# Candidate-stream gate for packed TurboQuant one-bit residuals and an
# optional PQ8 correction.  The scorer consumes packed signs, scalar/norm
# sidecars, and PQ codes directly; it never reconstructs float[384] rows.
add_executable(agent-memory-native-tq1-pq-direct-benchmark
    native-tq1-pq-direct-benchmark.cpp)
target_compile_features(agent-memory-native-tq1-pq-direct-benchmark PRIVATE cxx_std_17)
agent_memory_set_evaluator_source_manifest(
    agent-memory-native-tq1-pq-direct-benchmark
    "${CMAKE_CURRENT_SOURCE_DIR}/native-tq1-pq-direct-benchmark.cpp")
agent_memory_set_evaluator_build_environment(
    agent-memory-native-tq1-pq-direct-benchmark)

add_executable(agent-memory-native-plsq-benchmark
    native-plsq-benchmark.cpp)
target_compile_features(agent-memory-native-plsq-benchmark PRIVATE cxx_std_17)
agent_memory_set_evaluator_source_manifest(agent-memory-native-plsq-benchmark
    "${CMAKE_CURRENT_SOURCE_DIR}/native-plsq-benchmark.cpp")
agent_memory_set_evaluator_build_environment(agent-memory-native-plsq-benchmark)

add_executable(agent-memory-native-rslm1-benchmark
    native-rslm1-benchmark.cpp)
target_compile_features(agent-memory-native-rslm1-benchmark PRIVATE cxx_std_17)
agent_memory_set_evaluator_source_manifest(agent-memory-native-rslm1-benchmark
    "${CMAKE_CURRENT_SOURCE_DIR}/native-rslm1-benchmark.cpp")
agent_memory_set_evaluator_build_environment(agent-memory-native-rslm1-benchmark)

# Native packed ordinal THQ/ADC gate.  This benchmark is an exhaustive
# validation harness: it compares the 144-byte thermometer representation with
# a derived 96-byte ordinal payload and query-conditioned interval ADC.  It
# does not activate or license a production index.
add_executable(agent-memory-native-packed-thq-adc-benchmark
    native_packed_thq_adc_benchmark.cpp)
target_compile_features(agent-memory-native-packed-thq-adc-benchmark PRIVATE cxx_std_17)
target_include_directories(agent-memory-native-packed-thq-adc-benchmark
    PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(agent-memory-native-packed-thq-adc-benchmark PRIVATE
    agent_memory::json)

# Portable THQ4 interval² kernel-bakeoff target.  The target is always exposed;
# AGENT_MEMORY_NEUROUTE_ENABLE_AVX2 only enables its AVX2 arm and compile flags.
# The AVX2 path retains a canonical 96 B/document packed pair-major layout.
add_executable(agent-memory-thq-fastscan-kernel-benchmark
    thq_fastscan_kernel_benchmark.cpp)
target_compile_features(agent-memory-thq-fastscan-kernel-benchmark PRIVATE cxx_std_17)
set(AGENT_MEMORY_THQ_FASTSCAN_HAS_AVX2 0)
if(AGENT_MEMORY_NEUROUTE_ENABLE_AVX2
        AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i[3-6]86)$")
    set(AGENT_MEMORY_THQ_FASTSCAN_HAS_AVX2 1)
    if(MSVC)
        target_compile_options(agent-memory-thq-fastscan-kernel-benchmark PRIVATE /arch:AVX2)
    else()
        target_compile_options(agent-memory-thq-fastscan-kernel-benchmark PRIVATE -mavx2)
    endif()
endif()
target_compile_definitions(agent-memory-thq-fastscan-kernel-benchmark PRIVATE
    AGENT_MEMORY_THQ_FASTSCAN_HAS_AVX2=${AGENT_MEMORY_THQ_FASTSCAN_HAS_AVX2})

# Matched FastScan v3 bakeoff. This target keeps the historical v1 benchmark
# intact while comparing query-prepacked and block32 layouts in both dense and
# production-shaped candidate workloads.
add_executable(agent-memory-thq-fastscan-v3-benchmark
    thq_fastscan_v3_benchmark.cpp)
target_compile_features(agent-memory-thq-fastscan-v3-benchmark PRIVATE cxx_std_17)
if(AGENT_MEMORY_THQ_FASTSCAN_HAS_AVX2)
    if(MSVC)
        target_compile_options(agent-memory-thq-fastscan-v3-benchmark PRIVATE /arch:AVX2)
    else()
        target_compile_options(agent-memory-thq-fastscan-v3-benchmark PRIVATE -mavx2)
    endif()
endif()
target_compile_definitions(agent-memory-thq-fastscan-v3-benchmark PRIVATE
    AGENT_MEMORY_THQ_FASTSCAN_HAS_AVX2=${AGENT_MEMORY_THQ_FASTSCAN_HAS_AVX2})
target_link_libraries(agent-memory-thq-fastscan-v3-benchmark PRIVATE
    agent_memory::json)

set(AGENT_MEMORY_NEUROUTE_CODEC_HAS_SSE2 0)
set(AGENT_MEMORY_NEUROUTE_CODEC_HAS_AVX2 0)
add_library(agent_memory_neuroute_record_codec STATIC
    neuroute_record_codec.cpp
    neuroute_record_codec.hpp)
target_compile_features(agent_memory_neuroute_record_codec PRIVATE cxx_std_17)
target_include_directories(agent_memory_neuroute_record_codec PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i[3-6]86)$")
    target_sources(agent_memory_neuroute_record_codec PRIVATE
        neuroute_record_codec_sse2.cpp)
    if(NOT MSVC)
        set_source_files_properties(neuroute_record_codec_sse2.cpp
            PROPERTIES COMPILE_OPTIONS "-msse2")
    endif()
    set(AGENT_MEMORY_NEUROUTE_CODEC_HAS_SSE2 1)
    if(AGENT_MEMORY_NEUROUTE_ENABLE_AVX2)
        target_sources(agent_memory_neuroute_record_codec PRIVATE
            neuroute_record_codec_avx2.cpp)
        if(MSVC)
            set_source_files_properties(neuroute_record_codec_avx2.cpp
                PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
        else()
            set_source_files_properties(neuroute_record_codec_avx2.cpp
                PROPERTIES COMPILE_OPTIONS "-mavx2")
        endif()
        set(AGENT_MEMORY_NEUROUTE_CODEC_HAS_AVX2 1)
    endif()
endif()
target_compile_definitions(agent_memory_neuroute_record_codec PRIVATE
    AGENT_MEMORY_NEUROUTE_CODEC_HAS_SSE2=${AGENT_MEMORY_NEUROUTE_CODEC_HAS_SSE2}
    AGENT_MEMORY_NEUROUTE_CODEC_HAS_AVX2=${AGENT_MEMORY_NEUROUTE_CODEC_HAS_AVX2})
target_link_libraries(agent-memory-neuroute-r4-layout-benchmark PRIVATE
    agent_memory_neuroute_record_codec)

add_executable(agent-memory-neuroute-record-codec-contract
    neuroute_record_codec_contract.cpp)
target_compile_definitions(agent-memory-neuroute-record-codec-contract PRIVATE
    AGENT_MEMORY_NEUROUTE_CODEC_HAS_SSE2=${AGENT_MEMORY_NEUROUTE_CODEC_HAS_SSE2}
    AGENT_MEMORY_NEUROUTE_CODEC_HAS_AVX2=${AGENT_MEMORY_NEUROUTE_CODEC_HAS_AVX2}
    AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP=${AGENT_MEMORY_NEUROUTE_HAS_SIMDCOMP})
target_link_libraries(agent-memory-neuroute-record-codec-contract PRIVATE
    agent_memory::agent_memory agent_memory::json
    agent_memory_neuroute_record_codec)
if(TARGET agent_memory_neuroute_simdcomp)
    target_link_libraries(agent-memory-neuroute-record-codec-contract PRIVATE
        agent_memory_neuroute_simdcomp)
endif()
agent_memory_set_evaluator_source_manifest(
    agent-memory-neuroute-record-codec-contract
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_record_codec.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_record_codec.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_record_codec_sse2.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_record_codec_avx2.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_record_codec_contract.cpp")
agent_memory_set_evaluator_build_environment(
    agent-memory-neuroute-record-codec-contract)
agent_memory_set_evaluator_source_manifest(agent-memory-neuroute-final-representation
    "${CMAKE_CURRENT_SOURCE_DIR}/neuroute_final_representation.cpp"
)
agent_memory_set_evaluator_build_environment(agent-memory-neuroute-final-representation)
target_link_libraries(agent-memory-neuroute-final-representation
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

add_executable(agent-memory-aggregate-signature-bench
    aggregate_signature.cpp
)

target_link_libraries(agent-memory-aggregate-signature-bench
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

add_executable(agent-memory-binary-lifecycle-bench
    binary_lifecycle.cpp
)

target_link_libraries(agent-memory-binary-lifecycle-bench
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

if(WIN32)
    target_link_libraries(agent-memory-binary-lifecycle-bench PRIVATE Psapi)
endif()

add_executable(agent-memory-precomputed-artifact-verify
    precomputed_artifact_verify.cpp
)

target_link_libraries(agent-memory-precomputed-artifact-verify
    PRIVATE
        agent_memory::json
)

# Production-shaped ExactLexicalIndex top-k decision experiment.  The target
# compares source-pinned class-renamed search variants and isolated selectors;
# it does not alter production sources, public APIs, or retrieval defaults.
add_executable(agent-memory-exact-lexical-topk-decision
    exact_lexical_topk_decision.cpp
)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(agent_memory_lexical_topk_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated-lexical-topk")
execute_process(
    COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/generate-exact-lexical-topk-variants.py"
        --source-root "${PROJECT_SOURCE_DIR}"
        --output-dir "${agent_memory_lexical_topk_generated_dir}"
    RESULT_VARIABLE agent_memory_lexical_topk_generate_result
    OUTPUT_VARIABLE agent_memory_lexical_topk_generated_sha256
    OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT agent_memory_lexical_topk_generate_result EQUAL 0)
    message(FATAL_ERROR "Pinned lexical selector source generation failed: ${agent_memory_lexical_topk_generated_sha256}")
endif()
foreach(agent_memory_lexical_topk_class IN ITEMS
    ResearchPartialSortExactLexicalIndex
    ResearchNthElementExactLexicalIndex
    ResearchBoundedHeapExactLexicalIndex
    ResearchProfiledFullSortExactLexicalIndex
    ResearchProfiledPartialSortExactLexicalIndex
    ResearchProfiledNthElementExactLexicalIndex
    ResearchProfiledBoundedHeapExactLexicalIndex)
    target_sources(agent-memory-exact-lexical-topk-decision PRIVATE
        "${agent_memory_lexical_topk_generated_dir}/${agent_memory_lexical_topk_class}.cpp")
endforeach()
target_include_directories(agent-memory-exact-lexical-topk-decision PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${agent_memory_lexical_topk_generated_dir}"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/lexical")

execute_process(
    COMMAND git -C "${PROJECT_SOURCE_DIR}" rev-parse HEAD
    RESULT_VARIABLE agent_memory_lexical_topk_git_result
    OUTPUT_VARIABLE agent_memory_lexical_topk_source_commit
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
string(LENGTH "${agent_memory_lexical_topk_source_commit}" agent_memory_lexical_topk_source_length)
if(NOT agent_memory_lexical_topk_git_result EQUAL 0
   OR NOT agent_memory_lexical_topk_source_length EQUAL 40
   OR NOT "${agent_memory_lexical_topk_source_commit}" MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Exact lexical top-k decision requires a pinned source Git SHA")
endif()
set(AGENT_MEMORY_LEXICAL_TOPK_EXPECTED_PR_HEAD_SHA
    "${agent_memory_lexical_topk_source_commit}"
    CACHE STRING "Expected pull-request HEAD recorded by the lexical top-k receipt")
string(LENGTH "${AGENT_MEMORY_LEXICAL_TOPK_EXPECTED_PR_HEAD_SHA}" agent_memory_lexical_topk_expected_length)
if(NOT agent_memory_lexical_topk_expected_length EQUAL 40
   OR NOT "${AGENT_MEMORY_LEXICAL_TOPK_EXPECTED_PR_HEAD_SHA}" MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "AGENT_MEMORY_LEXICAL_TOPK_EXPECTED_PR_HEAD_SHA must be a lowercase 40-character SHA")
endif()

agent_memory_set_evaluator_source_manifest(agent-memory-exact-lexical-topk-decision
    "${CMAKE_CURRENT_SOURCE_DIR}/exact_lexical_topk_decision.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/generate-exact-lexical-topk-variants.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/validate-exact-lexical-topk-decision.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/lexical_topk_stage_profile.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/lexical-topk-stage-profiles.json"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/lexical/ExactLexicalIndex.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/lexical/ExactLexicalIndex.hpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/lexical/Lexical.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/lexical/Lexical.hpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/domain/Metadata.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/domain/Metadata.hpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/domain/MetadataFilter.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/domain/MetadataFilter.hpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/retrieval/HybridRetrievalEngine.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/retrieval/HybridRetrievalEngine.hpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/retrieval/IRetrievalEngine.hpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/domain/Sha256.cpp"
    "${PROJECT_SOURCE_DIR}/src/agent_memory/domain/Sha256.hpp")
target_compile_definitions(agent-memory-exact-lexical-topk-decision PRIVATE
    AGENT_MEMORY_LEXICAL_TOPK_SOURCE_COMMIT="${agent_memory_lexical_topk_source_commit}"
    AGENT_MEMORY_LEXICAL_TOPK_GENERATED_SOURCE_SHA256="${agent_memory_lexical_topk_generated_sha256}"
    AGENT_MEMORY_LEXICAL_TOPK_SYSTEM_NAME="${CMAKE_SYSTEM_NAME}"
    AGENT_MEMORY_LEXICAL_TOPK_SYSTEM_PROCESSOR="${CMAKE_SYSTEM_PROCESSOR}"
    AGENT_MEMORY_LEXICAL_TOPK_EXPECTED_PR_HEAD_SHA="${AGENT_MEMORY_LEXICAL_TOPK_EXPECTED_PR_HEAD_SHA}")
agent_memory_set_evaluator_build_environment(agent-memory-exact-lexical-topk-decision)
target_link_libraries(agent-memory-exact-lexical-topk-decision
    PRIVATE
        agent_memory::agent_memory
        agent_memory::json
)

if(AGENT_MEMORY_ENABLE_MDBX)
    add_executable(agent-memory-persistent-lexical-candidate-qualification
        persistent_lexical_candidate_qualification.cpp)
    target_link_libraries(agent-memory-persistent-lexical-candidate-qualification
        PRIVATE agent_memory::agent_memory agent_memory::json)
    set(_candidate_source_list "${PROJECT_SOURCE_DIR}/tools/lexical-research/persistent_candidate_sources.txt")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_candidate_source_list}")
    file(STRINGS "${_candidate_source_list}" _candidate_relative_sources)
    execute_process(COMMAND git -C "${PROJECT_SOURCE_DIR}" ls-files -- src cmake
        OUTPUT_VARIABLE _candidate_library_sources OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY)
    string(REPLACE "\n" ";" _candidate_library_sources "${_candidate_library_sources}")
    list(APPEND _candidate_relative_sources ${_candidate_library_sources})
    list(REMOVE_DUPLICATES _candidate_relative_sources)
    list(SORT _candidate_relative_sources)
    set(_candidate_sources)
    foreach(_candidate_source IN LISTS _candidate_relative_sources)
        list(APPEND _candidate_sources "${PROJECT_SOURCE_DIR}/${_candidate_source}")
    endforeach()
    agent_memory_set_evaluator_source_manifest(
        agent-memory-persistent-lexical-candidate-qualification ${_candidate_sources})
    agent_memory_set_evaluator_build_environment(
        agent-memory-persistent-lexical-candidate-qualification)
    set(AGENT_MEMORY_CANDIDATE_EXPECTED_HEAD
        "${agent_memory_lexical_topk_source_commit}" CACHE STRING
        "Expected PR HEAD for persistent candidate qualification")
    file(REAL_PATH "${PROJECT_SOURCE_DIR}/external/mdbx-containers" _candidate_pinned_containers)
    get_target_property(_candidate_actual_containers mdbx_containers::mdbx_containers SOURCE_DIR)
    file(REAL_PATH "${_candidate_actual_containers}" _candidate_actual_containers)
    file(REAL_PATH "${PROJECT_SOURCE_DIR}/external/libmdbx" _candidate_pinned_mdbx)
    set(_candidate_actual_mdbx "UNAVAILABLE")
    if(TARGET mdbx-static)
        get_target_property(_candidate_actual_mdbx mdbx-static SOURCE_DIR)
        file(REAL_PATH "${_candidate_actual_mdbx}" _candidate_actual_mdbx)
    endif()
    foreach(_candidate_dependency IN ITEMS libmdbx mdbx-containers)
        set(_candidate_dependency_revision "UNQUALIFIED_DEPENDENCY_MODE")
        # Do not label SYSTEM/AUTO or an alternate checkout with external/'s SHA.
        # The validator rejects these unqualified modes; other benchmark targets
        # remain buildable with their existing dependency choices.
        if(AGENT_MEMORY_MDBX_DEPS_MODE STREQUAL "BUNDLED"
           AND _candidate_actual_containers STREQUAL _candidate_pinned_containers
           AND _candidate_actual_mdbx STREQUAL _candidate_pinned_mdbx)
            execute_process(COMMAND git -C "${PROJECT_SOURCE_DIR}/external/${_candidate_dependency}" rev-parse HEAD
                OUTPUT_VARIABLE _candidate_dependency_revision OUTPUT_STRIP_TRAILING_WHITESPACE
                COMMAND_ERROR_IS_FATAL ANY)
        endif()
        if(_candidate_dependency STREQUAL "libmdbx")
            set(_candidate_libmdbx_revision "${_candidate_dependency_revision}")
        else()
            set(_candidate_containers_revision "${_candidate_dependency_revision}")
        endif()
    endforeach()
    target_compile_definitions(agent-memory-persistent-lexical-candidate-qualification PRIVATE
        AGENT_MEMORY_CANDIDATE_SOURCE_COMMIT="${agent_memory_lexical_topk_source_commit}"
        AGENT_MEMORY_CANDIDATE_EXPECTED_HEAD="${AGENT_MEMORY_CANDIDATE_EXPECTED_HEAD}"
        AGENT_MEMORY_CANDIDATE_LIBMDBX_REVISION="${_candidate_libmdbx_revision}"
        AGENT_MEMORY_CANDIDATE_MDBX_CONTAINERS_REVISION="${_candidate_containers_revision}")
endif()
