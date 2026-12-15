cmake_minimum_required(VERSION 3.18)
project(storage_replica_probe LANGUAGES CXX)

# Intentionally separate: no sync-enabled translation unit may link Agent Memory.
find_package(mdbx_containers CONFIG REQUIRED)
add_executable(replica_probe replica_probe.cpp)
target_compile_features(replica_probe PRIVATE cxx_std_17)
target_compile_definitions(replica_probe PRIVATE MDBXC_SYNC_ENABLED=1)
target_link_libraries(replica_probe PRIVATE mdbx_containers::mdbx_containers)
