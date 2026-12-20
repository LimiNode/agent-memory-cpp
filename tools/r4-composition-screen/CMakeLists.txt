cmake_minimum_required(VERSION 3.20)
project(r4_screen LANGUAGES CXX)

# Compile the specific private kernels under test. Never install a runner,
# expose these headers, or pick a checkout silently from the workspace.
set(PACKED_SOURCE "" CACHE PATH "Agent Memory packed producer source")
set(LSQ_SOURCE "" CACHE PATH "Agent Memory LSQ32 source")
set(ADC_SOURCE "${PACKED_SOURCE}" CACHE PATH "Agent Memory THQ4 byte LUT source")
if(NOT PACKED_SOURCE OR NOT LSQ_SOURCE OR NOT ADC_SOURCE)
    message(FATAL_ERROR "Pass the explicit packed, ADC and LSQ32 source revisions")
endif()
set(adc_header "src/agent_memory/index/Thq4IntervalAdcInternal.hpp")
file(SHA256 "${PACKED_SOURCE}/${adc_header}" packed_adc)
file(SHA256 "${ADC_SOURCE}/${adc_header}" source_adc)
if(NOT packed_adc STREQUAL source_adc)
    message(FATAL_ERROR "The packed producer and ADC use different private headers")
endif()

function(screen_options target)
    target_compile_features(${target} PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /fp:strict)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
    endif()
endfunction()

set(packed "${PACKED_SOURCE}/src/agent_memory")
add_library(screen_encoders STATIC
    "${packed}/domain/Sha256.cpp"
    "${packed}/index/PackedTq1Pq8ScorerInternal.cpp"
    "${ADC_SOURCE}/src/agent_memory/index/Thq4IntervalAdcInternal.cpp")
target_include_directories(screen_encoders PUBLIC "${PACKED_SOURCE}/src")
screen_options(screen_encoders)

add_executable(r4_screen main.cpp
    "${packed}/index/SharedInt8ScoringInternal.cpp"
    "${LSQ_SOURCE}/src/agent_memory/index/PackedLsq32ScorerInternal.cpp")
target_link_libraries(r4_screen PRIVATE screen_encoders)
target_include_directories(r4_screen PRIVATE "${PACKED_SOURCE}/src" "${LSQ_SOURCE}/src")
screen_options(r4_screen)
