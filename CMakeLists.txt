cmake_minimum_required(VERSION 3.28)

# Kvasir_SDK: KVASIR_ROOT (variable or environment), else the checkout next to this repository, else fetched; the chip
# package and kvasir_devices the same way (kvasir_locate: Kvasir_SDK cmake/kvasir_locate.cmake)
if(NOT KVASIR_ROOT AND DEFINED ENV{KVASIR_ROOT})
    set(KVASIR_ROOT "$ENV{KVASIR_ROOT}")
endif()
if(NOT KVASIR_ROOT AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/../Kvasir_SDK/cmake/kvasir_locate.cmake")
    get_filename_component(KVASIR_ROOT "${CMAKE_CURRENT_LIST_DIR}/../Kvasir_SDK" ABSOLUTE)
elseif(NOT KVASIR_ROOT)
    include(FetchContent)
    FetchContent_Declare(
        kvasir_sdk
        GIT_REPOSITORY https://github.com/kvasir-io/Kvasir_SDK.git
        GIT_TAG master
        GIT_SHALLOW TRUE
        GIT_SUBMODULES "" SOURCE_SUBDIR fetch-only)
    FetchContent_MakeAvailable(kvasir_sdk)
    set(KVASIR_ROOT "${kvasir_sdk_SOURCE_DIR}")
endif()
include("${KVASIR_ROOT}/cmake/kvasir_locate.cmake")
kvasir_locate(USE_ENVIRONMENT SDK_SUBMODULES ALL CHIP chip_atsame51 DEVICES)

include(${KVASIR_ROOT}/cmake/kvasir.cmake)

project(
    "smart_hive"
    VERSION 0.2.0
    DESCRIPTION "Bee hive sensor nodes on CAN: a scale and a brood frame probe, using Kvasir SDK")

# util.cmake pulls in KVASIR_DEVICES_ROOT itself and defines kvasir::devices (the I2C engine with the SHT3x, SCD4x,
# SGP40 and TCA9548A descriptions, and the AD7124 driver). It also adds uc_log, and with it aglio, which the CAN packets
# are serialized with - there is no aglio or recreated_goon submodule any more: aglio reflects an aggregate by itself,
# so nothing generates type descriptors.
include(${KVASIR_ROOT}/cmake/util.cmake)

# Two firmwares for the same board family, four variants each - scale_debug, scale_release, scale_release_log,
# scale_sanitize and the same for frame. linker/app.ld keeps the last two 8 KiB flash blocks out of the image: the
# scale's calibration store (a CellStore), which the chip's own script does not know about.
foreach(_firmware scale frame)
    kvasir_executable_variants(
        ${_firmware}
        SOURCES
        src/${_firmware}.cpp
        LIBRARIES
        aglio::aglio
        kvasir::devices
        LINKER_FILE
        linker/app.ld)
endforeach()
