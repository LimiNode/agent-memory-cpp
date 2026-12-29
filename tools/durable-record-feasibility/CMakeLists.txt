cmake_minimum_required(VERSION 3.20)
project(durable_record_feasibility LANGUAGES CXX)

set(AGENT_MEMORY_ENABLE_MDBX ON)
set(AGENT_MEMORY_BUILD_TESTS OFF)
set(AGENT_MEMORY_BUILD_EXAMPLES OFF)
set(AGENT_MEMORY_ENABLE_JSON OFF)
add_subdirectory(../.. agent-memory)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

add_executable(agent_memory_record_transaction_probe transaction_probe.cpp)
target_compile_features(agent_memory_record_transaction_probe PRIVATE cxx_std_17)
target_link_libraries(agent_memory_record_transaction_probe PRIVATE
    agent_memory::agent_memory mdbx_containers::mdbx_containers)
enable_testing()
add_test(NAME record_transaction_feasibility COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/check_transaction_probe.py"
    "$<TARGET_FILE:agent_memory_record_transaction_probe>")
set_tests_properties(record_transaction_feasibility PROPERTIES TIMEOUT 90)
