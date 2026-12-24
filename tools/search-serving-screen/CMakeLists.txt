cmake_minimum_required(VERSION 3.20)
project(search_serving_screen LANGUAGES CXX)

find_package(MDBX CONFIG REQUIRED)
set(MANAGED_HEADERS "" CACHE PATH "mdbx-containers include directory")
set(JSON_HEADERS "" CACHE PATH "nlohmann/json single_include")
set(ADC_TREE "" CACHE PATH "Frozen #817 checkout for the byte-LUT experiment")
option(BORROWED "Build the Storage managed-view candidate instead of owning reads" ON)
option(STRICT_TABLES "Exercise caller-bound tables on the managed substrate" OFF)
option(CENTERED_FINE "Recenter validated FF codes during resident tile preparation" OFF)
if(NOT EXISTS "${MANAGED_HEADERS}/mdbx_containers/KeyValueTable.hpp" OR
   NOT EXISTS "${ADC_TREE}/src/agent_memory/index/Thq4IntervalAdcInternal.cpp")
    message(FATAL_ERROR "Pass MANAGED_HEADERS and ADC_TREE explicitly")
endif()
set(core "${CMAKE_CURRENT_SOURCE_DIR}/../../src/agent_memory")
add_executable(screen screen.cpp routed.cpp kernels.cpp storage.cpp allocations.cpp
    "${core}/domain/Sha256.cpp" "${core}/index/VectorSimilarityComputer.cpp"
    "${core}/index/PackedLsq32ScorerInternal.cpp"
    "${core}/lexical/Lexical.cpp" "${core}/lexical/Tokenizer.cpp"
    "${core}/domain/Identifiers.cpp" "${core}/embedding/embedding_types.cpp"
    "${ADC_TREE}/src/agent_memory/index/Thq4IntervalAdcInternal.cpp")
target_compile_features(screen PRIVATE cxx_std_17)
if(STRICT_TABLES)
    if(NOT BORROWED OR NOT EXISTS "${MANAGED_HEADERS}/mdbx_containers/TransactionTable.hpp")
        message(FATAL_ERROR "Strict reads need transaction-bound views")
    endif()
    target_sources(screen PRIVATE "${core}/infrastructure/mdbx/MdbxStorageContext.cpp" chain_check.cpp)
    target_compile_definitions(screen PRIVATE AGENT_MEMORY_HAS_MDBX=1 MDBXC_SYNC_ENABLED=0)
endif()
set_target_properties(screen PROPERTIES CXX_EXTENSIONS OFF)
target_compile_definitions(screen PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
    AGENT_MEMORY_NATIVE_FULL_CORPUS_HAS_AVX2=1 AGENT_MEMORY_THQ_FASTSCAN_HAS_AVX2=1
    AGENT_MEMORY_SCREEN_BORROWED=$<BOOL:${BORROWED}>
    AGENT_MEMORY_SCREEN_STRICT=$<BOOL:${STRICT_TABLES}>
    AGENT_MEMORY_SCREEN_CENTERED=$<BOOL:${CENTERED_FINE}>)
target_include_directories(screen PRIVATE "${ADC_TREE}/src" ../../src)
target_include_directories(screen SYSTEM PRIVATE "${JSON_HEADERS}" "${MANAGED_HEADERS}")
target_link_libraries(screen PRIVATE mdbx::mdbx)
if(WIN32)
    target_link_libraries(screen PRIVATE psapi pdh)
endif()
if(MSVC)
    target_compile_options(screen PRIVATE /utf-8 /fp:strict /Zc:__cplusplus /arch:AVX2 /W4 /Gy)
    target_link_options(screen PRIVATE /OPT:REF)
else()
    target_compile_options(screen PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off -mavx2 -fno-fast-math
        -ffunction-sections -fdata-sections)
    target_link_options(screen PRIVATE -Wl,--gc-sections)
endif()
enable_testing()
add_test(NAME self_check COMMAND screen check "${CMAKE_BINARY_DIR}")

set(PACKED_TREE "" CACHE PATH "Packed producer tree at e715b727")
set(REPLAY_TREE "" CACHE PATH "Matched #829 replay tree at a45bb118")
if(PACKED_TREE OR REPLAY_TREE)
    if(NOT STRICT_TABLES OR NOT CENTERED_FINE OR NOT EXISTS "${REPLAY_TREE}/tools/agent-memory-bench/Rslm1Transform.hpp")
        message(FATAL_ERROR "Compact screen requires strict tables, centered FF and #829")
    endif()
    # Borrow the two private math headers only. Never shadow this tree's
    # storage adapter (or other headers) with an entire earlier checkout.
    set(adc_header "agent_memory/index/Thq4IntervalAdcInternal.hpp")
    file(SHA256 "${PACKED_TREE}/src/${adc_header}" writer_header)
    file(SHA256 "${ADC_TREE}/src/${adc_header}" reader_header)
    if(NOT writer_header STREQUAL reader_header)
        message(FATAL_ERROR "Mixed ADC headers")
    endif()
    foreach(header IN ITEMS "${adc_header}" "agent_memory/index/PackedTq1Pq8ScorerInternal.hpp")
        configure_file("${PACKED_TREE}/src/${header}"
                       "${CMAKE_CURRENT_BINARY_DIR}/private/${header}" COPYONLY)
    endforeach()
    function(compact_options target)
        target_compile_features(${target} PRIVATE cxx_std_17)
        set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
        target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/private" ../../src)
        target_include_directories(${target} SYSTEM PRIVATE "${JSON_HEADERS}" "${MANAGED_HEADERS}"
            "${REPLAY_TREE}/tools/agent-memory-bench")
        target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
            AGENT_MEMORY_NATIVE_FULL_CORPUS_HAS_AVX2=1 AGENT_MEMORY_THQ_FASTSCAN_HAS_AVX2=1
            AGENT_MEMORY_SCREEN_CENTERED=1 AGENT_MEMORY_SCREEN_STRICT=1 AGENT_MEMORY_SCREEN_BORROWED=1
            AGENT_MEMORY_HAS_MDBX=1 MDBXC_SYNC_ENABLED=0)
        if(MSVC)
            target_compile_options(${target} PRIVATE /utf-8 /fp:strict /Zc:__cplusplus /arch:AVX2 /W4 /Gy)
            target_link_options(${target} PRIVATE /OPT:REF)
        else()
            target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off -mavx2 -mf16c
                -fno-fast-math -ffunction-sections -fdata-sections)
            target_link_options(${target} PRIVATE -Wl,--gc-sections)
        endif()
    endfunction()
    add_library(compact_math STATIC "${core}/domain/Sha256.cpp"
        "${PACKED_TREE}/src/agent_memory/index/PackedTq1Pq8ScorerInternal.cpp"
        "${ADC_TREE}/src/agent_memory/index/Thq4IntervalAdcInternal.cpp")
    compact_options(compact_math)
    add_executable(encode compact/encode.cpp)
    compact_options(encode)
    target_link_libraries(encode PRIVATE compact_math)
    add_executable(tq_norm compact/tq_norm.cpp)
    compact_options(tq_norm)
    add_library(compact_scores STATIC compact/final.cpp routed.cpp kernels.cpp
        "${core}/embedding/embedding_types.cpp"
        "${core}/index/PackedLsq32ScorerInternal.cpp" "${core}/index/VectorSimilarityComputer.cpp")
    compact_options(compact_scores)
    target_link_libraries(compact_scores PUBLIC compact_math)
    add_executable(quality compact/quality.cpp)
    compact_options(quality)
    target_link_libraries(quality PRIVATE compact_scores)
    set(HAMMING_TREE "" CACHE PATH "Optional research-only packed THQ4 kernel at aa8c885a")
    if(HAMMING_TREE)
        # Compile against the same ADC header as compact_math. Quoted includes
        # in another source tree would otherwise pick its older class definition.
        foreach(ext IN ITEMS cpp hpp)
            set(hamming "agent_memory/index/Thq4OrdinalHammingInternal.${ext}")
            configure_file("${HAMMING_TREE}/src/${hamming}"
                           "${CMAKE_CURRENT_BINARY_DIR}/private/${hamming}" COPYONLY)
        endforeach()
        configure_file("${core}/index/BinarySignature.hpp"
                       "${CMAKE_CURRENT_BINARY_DIR}/private/agent_memory/index/BinarySignature.hpp" COPYONLY)
        add_library(ordinal STATIC
            "${CMAKE_CURRENT_BINARY_DIR}/private/agent_memory/index/Thq4OrdinalHammingInternal.cpp"
            "${core}/index/BinarySignature.cpp")
        target_compile_features(ordinal PRIVATE cxx_std_17)
        target_include_directories(ordinal PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/private" ../../src)
        target_link_libraries(ordinal PUBLIC compact_math)
        add_executable(holdout compact/next/holdout.cpp)
        compact_options(holdout)
        target_link_libraries(holdout PRIVATE compact_scores ordinal)
        add_executable(narrow compact/next/narrow.cpp)
        compact_options(narrow)
        target_link_libraries(narrow PRIVATE compact_scores ordinal)
        add_test(NAME shared_step_check COMMAND narrow --check-step)
    endif()
    add_executable(thermometer compact/thermometer.cpp "${core}/index/BinarySignature.cpp")
    compact_options(thermometer)
    target_link_libraries(thermometer PRIVATE compact_scores)
    add_test(NAME half_checks COMMAND quality check)
    add_executable(routes compact/routes.cpp)
    compact_options(routes)
    target_link_libraries(routes PRIVATE compact_scores psapi pdh)
    foreach(tool IN ITEMS fixture physical serve federation)
        add_executable(${tool} compact/${tool}.cpp "${core}/infrastructure/mdbx/MdbxStorageContext.cpp")
        compact_options(${tool})
        target_link_libraries(${tool} PRIVATE compact_scores mdbx::mdbx psapi pdh)
    endforeach()
    if(TARGET ordinal)
        target_compile_definitions(serve PRIVATE SCREEN_QUALIFY_PACKED_ORDINAL=1)
        target_link_libraries(serve PRIVATE ordinal)
    endif()
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        set(SCREEN_PDH_INSTANCE "" CACHE STRING "Optional Windows physical disk for output tests")
        add_test(NAME compact_fixture COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/compact/check_fixture.py"
            "$<TARGET_FILE:fixture>" "$<TARGET_FILE:serve>" "$<TARGET_FILE:physical>"
            "${CMAKE_CURRENT_BINARY_DIR}" "--disk=${SCREEN_PDH_INSTANCE}")
        if(TARGET ordinal)
            add_test(NAME heldout_fixture COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/compact/next/check_next.py"
                "$<TARGET_FILE:encode>" "$<TARGET_FILE:holdout>" "$<TARGET_FILE:fixture>"
                "$<TARGET_FILE:serve>" "${CMAKE_CURRENT_BINARY_DIR}")
        endif()
    endif()
endif()
