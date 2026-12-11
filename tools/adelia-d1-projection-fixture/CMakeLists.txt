cmake_minimum_required(VERSION 3.20)
project(adelia_d1_projection_fixture LANGUAGES CXX)

# Out-of-tree consumer only. The libraries never depend on one another.
set(ADELIA_SOURCE_DIR "" CACHE PATH "Clean ADELIA checkout at the pinned D1 revision")
set(adelia_d1_revision 30a27a22e4163e505ee7b6cae04667b7dd6d3186)
if(NOT IS_DIRECTORY "${ADELIA_SOURCE_DIR}/src/adelia/durable")
    message(FATAL_ERROR "Set ADELIA_SOURCE_DIR to the pinned ADELIA checkout (see README.md)")
endif()

find_package(Git REQUIRED)
set(git_env "${CMAKE_COMMAND}" -E env --unset=GIT_DIR --unset=GIT_WORK_TREE
    --unset=GIT_COMMON_DIR --unset=GIT_INDEX_FILE -- "${GIT_EXECUTABLE}")
execute_process(COMMAND ${git_env} -C "${ADELIA_SOURCE_DIR}" rev-parse HEAD
    RESULT_VARIABLE git_result OUTPUT_VARIABLE adelia_head OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT git_result EQUAL 0 OR NOT adelia_head STREQUAL adelia_d1_revision)
    message(FATAL_ERROR "Expected ADELIA revision ${adelia_d1_revision}; found ${adelia_head}")
endif()
execute_process(COMMAND ${git_env} -C "${ADELIA_SOURCE_DIR}" status --porcelain --untracked-files=normal
    RESULT_VARIABLE git_result OUTPUT_VARIABLE adelia_changes OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT git_result EQUAL 0 OR NOT adelia_changes STREQUAL "")
    message(FATAL_ERROR "ADELIA checkout must be clean")
endif()

find_package(agent_memory CONFIG REQUIRED)
set(ADELIA_BUILD_TESTS OFF)
set(ADELIA_BUILD_EXAMPLES OFF)
add_subdirectory("${ADELIA_SOURCE_DIR}" adelia EXCLUDE_FROM_ALL)

add_executable(adelia_d1_projection_fixture fixture.cpp)
target_compile_features(adelia_d1_projection_fixture PRIVATE cxx_std_17)
target_link_libraries(adelia_d1_projection_fixture PRIVATE
    agent_memory::agent_memory adelia::durable)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
enable_testing()
add_test(NAME adelia_d1_projection COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/check_projection.py"
    "$<TARGET_FILE:adelia_d1_projection_fixture>")
set_tests_properties(adelia_d1_projection PROPERTIES TIMEOUT 60)
