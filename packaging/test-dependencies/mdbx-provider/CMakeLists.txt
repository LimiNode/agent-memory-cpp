cmake_minimum_required(VERSION 3.20)
project(agent_memory_mdbx_provider LANGUAGES C CXX)

if(NOT DEFINED MDBX_SOURCE_DIR OR NOT EXISTS "${MDBX_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "MDBX_SOURCE_DIR must point to a libmdbx source tree")
endif()
set(_AGENT_MEMORY_MDBX_SOURCE_DIR "${MDBX_SOURCE_DIR}")

set(MDBX_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(MDBX_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(MDBX_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(MDBX_BUILD_CXX ON CACHE BOOL "" FORCE)
add_subdirectory("${_AGENT_MEMORY_MDBX_SOURCE_DIR}" mdbx-build EXCLUDE_FROM_ALL)
# Expose the requested archive in the parent Visual Studio solution without
# importing the upstream project's install rules or unrelated targets.
set_target_properties(mdbx-static PROPERTIES PUBLIC_HEADER "" EXCLUDE_FROM_ALL OFF)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

install(TARGETS mdbx-static
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(FILES
    "${_AGENT_MEMORY_MDBX_SOURCE_DIR}/mdbx.h"
    "${_AGENT_MEMORY_MDBX_SOURCE_DIR}/mdbx.h++"
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

set(_MDBX_PACKAGE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/mdbx")
get_target_property(_MDBX_ARCHIVE_NAME mdbx-static OUTPUT_NAME)
set(_MDBX_ARCHIVE_FILE "${CMAKE_STATIC_LIBRARY_PREFIX}${_MDBX_ARCHIVE_NAME}${CMAKE_STATIC_LIBRARY_SUFFIX}")
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/mdbxConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/mdbxConfig.cmake"
    INSTALL_DESTINATION "${_MDBX_PACKAGE_INSTALL_DIR}"
    NO_CHECK_REQUIRED_COMPONENTS_MACRO
)
get_directory_property(_MDBX_PROVIDER_VERSION
    DIRECTORY "${_AGENT_MEMORY_MDBX_SOURCE_DIR}" DEFINITION MDBX_VERSION)
if(NOT _MDBX_PROVIDER_VERSION)
    message(FATAL_ERROR "The selected libmdbx source did not report its version")
endif()
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/mdbxConfigVersion.cmake"
    VERSION "${_MDBX_PROVIDER_VERSION}"
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/mdbxConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/mdbxConfigVersion.cmake"
    DESTINATION "${_MDBX_PACKAGE_INSTALL_DIR}"
)
