set(OSMAND_ROOT "${CMAKE_BINARY_DIR}/native")
set(OSMAND_UPSTREAM "${PROJECT_SOURCE_DIR}/.." CACHE PATH "Directory containing the OsmAnd checkouts")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/scripts/prepare-native.sh"
    "${PROJECT_SOURCE_DIR}/patches/native/core-marker-upload.patch")
execute_process(
    COMMAND bash "${PROJECT_SOURCE_DIR}/scripts/prepare-native.sh" "${OSMAND_ROOT}" "${OSMAND_UPSTREAM}"
    COMMAND_ERROR_IS_FATAL ANY
)

set(CMAKE_TARGET_OS linux)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(CMAKE_COMPILER_FAMILY gcc)
else()
    string(TOLOWER "${CMAKE_CXX_COMPILER_ID}" CMAKE_COMPILER_FAMILY)
endif()

set(CMAKE_TARGET_CPU_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(CMAKE_TARGET_CPU_ARCH arm64)
    set(CMAKE_TARGET_CPU_ARCH_FAMILY arm64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|i.86)$")
    set(CMAKE_TARGET_CPU_ARCH_FAMILY x86)
else()
    message(FATAL_ERROR "Unsupported CPU: ${CMAKE_SYSTEM_PROCESSOR}")
endif()

set(CMAKE_SHARED_LIBS_ALLOWED_ON_TARGET ON)
set(CMAKE_STATIC_LIBS_ALLOWED_ON_TARGET OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_compile_definitions(
    OSMAND_TARGET_OS_linux
    OSMAND_TARGET_CPU_ARCH_${CMAKE_TARGET_CPU_ARCH}
    OSMAND_TARGET_CPU_ARCH_FAMILY_${CMAKE_TARGET_CPU_ARCH_FAMILY}
    OSMAND_COMPILER_FAMILY_${CMAKE_COMPILER_FAMILY}
    __STDC_FORMAT_MACROS=1
)

include("${OSMAND_ROOT}/build/utils/common.cmake")
set(osmlin_saved_tar_options "$ENV{TAR_OPTIONS}")
set(ENV{TAR_OPTIONS} "$ENV{TAR_OPTIONS} --no-same-owner")
include("${OSMAND_ROOT}/core/core.cmake")
# The bundled static HarfBuzz is private to the core. Exporting its hb_*
# symbols lets platform libraries bind to a different HarfBuzz ABI.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(OsmAndCore_shared PRIVATE
        "LINKER:--exclude-libs,$<TARGET_FILE_NAME:harfbuzz_static>")
endif()
# Android measures GPX distances on the WGS84 ellipsoid.
target_sources(GeographicLib_STATIC PRIVATE
    "${OSMAND_ROOT}/core/externals/geographiclib/upstream.patched/src/Geodesic.cpp"
    "${OSMAND_ROOT}/core/externals/geographiclib/upstream.patched/src/GeodesicLine.cpp"
)
set_property(DIRECTORY "${OSMAND_ROOT}/core/tools" PROPERTY EXCLUDE_FROM_ALL TRUE)
set(ENV{TAR_OPTIONS} "${osmlin_saved_tar_options}")

file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/resources")
execute_process(
    COMMAND bash "${OSMAND_ROOT}/resources/list-resources.sh"
        "${OSMAND_ROOT}/resources" "${CMAKE_BINARY_DIR}/resources/resources-bundle.cmake"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/resources"
    OUTPUT_QUIET
    COMMAND_ERROR_IS_FATAL ANY
)
include("${OSMAND_ROOT}/resources/resources.cmake")
