cmake_minimum_required(VERSION 3.20)
project(r4_screen LANGUAGES CXX)

# Compile the specific private kernels under test. Never install a runner,
# expose these headers, or pick a checkout silently from the workspace.
set(PACKED_SOURCE "" CACHE PATH "Agent Memory packed producer source")
set(LSQ_SOURCE "" CACHE PATH "Agent Memory LSQ32 source")
if(NOT PACKED_SOURCE OR NOT LSQ_SOURCE)
    message(FATAL_ERROR "Pass the explicit packed and LSQ32 source revisions")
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
    "${packed}/index/Thq4IntervalAdcInternal.cpp")
target_include_directories(screen_encoders PUBLIC "${PACKED_SOURCE}/src")
screen_options(screen_encoders)

add_executable(r4_screen main.cpp
    "${packed}/index/SharedInt8ScoringInternal.cpp"
    "${LSQ_SOURCE}/src/agent_memory/index/PackedLsq32ScorerInternal.cpp")
target_link_libraries(r4_screen PRIVATE screen_encoders)
target_include_directories(r4_screen PRIVATE "${PACKED_SOURCE}/src" "${LSQ_SOURCE}/src")
screen_options(r4_screen)

option(R4_DELTA "Build the private MDBX incremental probe" OFF)
if(R4_DELTA)
    find_package(mdbx CONFIG REQUIRED)
    find_package(Threads REQUIRED)
    add_executable(r4_delta delta.cpp)
    if(WIN32)
        target_compile_definitions(r4_delta PRIVATE NOMINMAX)
    endif()
    target_link_libraries(r4_delta PRIVATE screen_encoders mdbx::mdbx Threads::Threads)
    screen_options(r4_delta)
endif()
