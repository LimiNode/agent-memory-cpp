cmake_minimum_required(VERSION 3.20)
project(adelia_d1_record_adapter LANGUAGES CXX)

set(ADELIA_SOURCE_DIR "" CACHE PATH "Clean checkout of pinned ADELIA source")
option(AGENT_MEMORY_EXPERIMENTAL_ADELIA_SESSION_STORAGE "Test the optional ADELIA session owner over R2" OFF)
set(adelia_revision 30a27a22e4163e505ee7b6cae04667b7dd6d3186)
if(AGENT_MEMORY_EXPERIMENTAL_ADELIA_SESSION_STORAGE)
    set(adelia_revision cce89143365adfeb375403c441394b9ff03afc70)
endif()
if(NOT IS_DIRECTORY "${ADELIA_SOURCE_DIR}/src/adelia/durable")
    message(FATAL_ERROR "Set ADELIA_SOURCE_DIR to the pinned ADELIA checkout")
endif()
find_package(Git REQUIRED)
set(git_env "${CMAKE_COMMAND}" -E env --unset=GIT_DIR --unset=GIT_WORK_TREE
    --unset=GIT_COMMON_DIR --unset=GIT_INDEX_FILE -- "${GIT_EXECUTABLE}")
execute_process(COMMAND ${git_env} -C "${ADELIA_SOURCE_DIR}" rev-parse HEAD
    RESULT_VARIABLE head_result OUTPUT_VARIABLE adelia_head OUTPUT_STRIP_TRAILING_WHITESPACE)
execute_process(COMMAND ${git_env} -C "${ADELIA_SOURCE_DIR}" status --porcelain --untracked-files=normal
    RESULT_VARIABLE status_result OUTPUT_VARIABLE adelia_changes OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT head_result EQUAL 0 OR NOT status_result EQUAL 0 OR
    NOT adelia_head STREQUAL adelia_revision OR NOT adelia_changes STREQUAL "")
    message(FATAL_ERROR "Expected a clean ADELIA checkout at ${adelia_revision}")
endif()

find_package(agent_memory CONFIG REQUIRED)
set(ADELIA_BUILD_TESTS OFF)
set(ADELIA_BUILD_EXAMPLES OFF)
add_subdirectory("${ADELIA_SOURCE_DIR}" adelia EXCLUDE_FROM_ALL)

add_library(adelia_d1_record_adapter STATIC adapter.cpp)
target_compile_features(adelia_d1_record_adapter PUBLIC cxx_std_17)
target_include_directories(adelia_d1_record_adapter PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(adelia_d1_record_adapter PUBLIC agent_memory::agent_memory adelia::durable)

find_package(mdbx_containers CONFIG REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(adelia_d1_record_adapter_test fixture.cpp)
target_link_libraries(adelia_d1_record_adapter_test PRIVATE
    adelia_d1_record_adapter adelia::workflow mdbx_containers::mdbx_containers)
enable_testing()
add_test(NAME adelia_d1_record_adapter COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/check_adapter.py" "$<TARGET_FILE:adelia_d1_record_adapter_test>")
set_tests_properties(adelia_d1_record_adapter PROPERTIES TIMEOUT 60)

if(AGENT_MEMORY_EXPERIMENTAL_ADELIA_SESSION_STORAGE)
    target_compile_definitions(adelia_d1_record_adapter PRIVATE AGENT_MEMORY_EXPERIMENTAL_ADELIA_SESSION_STORAGE)
    target_link_libraries(adelia_d1_record_adapter PUBLIC adelia::integration mdbx_containers::mdbx_containers)
    add_executable(adelia_verified_session_test session_fixture.cpp)
    target_link_libraries(adelia_verified_session_test PRIVATE adelia_d1_record_adapter)
    add_test(NAME adelia_verified_session COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/check_session.py" "$<TARGET_FILE:adelia_verified_session_test>")
    set_tests_properties(adelia_verified_session PROPERTIES TIMEOUT 90)
endif()
