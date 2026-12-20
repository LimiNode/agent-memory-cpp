cmake_minimum_required(VERSION 3.20)
project(search_serving_screen LANGUAGES CXX)

find_package(MDBX CONFIG REQUIRED)
set(MANAGED_HEADERS "" CACHE PATH "mdbx-containers include directory")
set(JSON_HEADERS "" CACHE PATH "nlohmann/json single_include")
set(ADC_TREE "" CACHE PATH "Frozen #817 checkout for the byte-LUT experiment")
option(BORROWED "Build the Storage managed-view candidate instead of owning reads" ON)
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
set_target_properties(screen PROPERTIES CXX_EXTENSIONS OFF)
target_compile_definitions(screen PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
    AGENT_MEMORY_NATIVE_FULL_CORPUS_HAS_AVX2=1 AGENT_MEMORY_THQ_FASTSCAN_HAS_AVX2=1
    AGENT_MEMORY_SCREEN_BORROWED=$<BOOL:${BORROWED}>)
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
