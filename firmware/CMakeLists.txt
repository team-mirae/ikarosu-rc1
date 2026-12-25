# ikarosu-rc1 clean-room firmware for the REALFORCE RC1 JIS (C1HJ), STM32L433RC, application region 0x08010000.
# Build with firmware/build.sh (Docker toolchain image ikarosu-toolchain, as ikarosu).
cmake_minimum_required(VERSION 3.20)
project(ikarosu_rc1_fw C ASM)

set(RC1_VERSION "" CACHE STRING "Version: firmware/VERSION, then -<commit> (build.sh)")
# Topre version bytes for 02 and the .rfb footer (REENGINEER.md "Version A0.0n"): 0A 00 00 0D = A0.0D.
set(RC1_TOPRE_VERSION "0x0A00000D" CACHE STRING "Topre version word, 0x0A0000xx, at most 0x0A000102 (A0.12)")
if(RC1_VERSION STREQUAL "")
  file(STRINGS ${CMAKE_SOURCE_DIR}/VERSION _v LIMIT_COUNT 1)
  set(RC1_VERSION "${_v}-dev")
endif()
if(NOT RC1_VERSION MATCHES "^[A-Za-z0-9._-]+$")
  message(FATAL_ERROR "RC1_VERSION may hold only letters, digits, '.', '_' and '-': ${RC1_VERSION}")
endif()
if(NOT RC1_TOPRE_VERSION MATCHES "^0x0A0001(0[0-2])$|^0x0A0000[0-9A-Fa-f][0-9A-Fa-f]$")
  message(FATAL_ERROR "RC1_TOPRE_VERSION must be 0x0A0000xx or 0x0A000100-0x0A000102: ${RC1_TOPRE_VERSION}")
endif()

# usb.md 5: ON = feature 1 (interface 1 offset 31 = 02, NKRO reports in report protocol); OFF = RC1_STOCK_DESCRIPTORS
# (byte-identical to A0.12, keys as boot-format reports on interface 0 in both protocols).
option(RC1_NKRO "NKRO (feature 1)" ON)
# ON = feature 2 (usb.md 5, vial.md): interface 4, serial string "vial:f64c2b3c", the Vial channel and the Vial store
# in flash page 99. Needs RC1_NKRO.
option(RC1_VIAL "Vial without a definition file (feature 2)" ON)
if(RC1_NKRO)
  set(RC1_USB_DEF RC1_NKRO=1)
else()
  set(RC1_USB_DEF RC1_STOCK_DESCRIPTORS=1)
endif()
if(RC1_VIAL)
  if(NOT RC1_NKRO)
    message(FATAL_ERROR "RC1_VIAL needs RC1_NKRO (usb.md 5)")
  endif()
  list(APPEND RC1_USB_DEF RC1_VIAL=1)
endif()

set(GEN_DIR ${CMAKE_BINARY_DIR}/generated)
file(WRITE ${GEN_DIR}/rc1_version.h.tmp "#define RC1_VERSION_STRING \"${RC1_VERSION}\"\n")
configure_file(${GEN_DIR}/rc1_version.h.tmp ${GEN_DIR}/rc1_version.h COPYONLY)

# vial.md 8: the embedded definition, generated at build time from vial/vial.json (as ikarosu's generator).
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(
  OUTPUT ${GEN_DIR}/vial_definition.h
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/vial/gen_vial_definition.py
          ${CMAKE_SOURCE_DIR}/vial/vial.json ${GEN_DIR}/vial_definition.h
  DEPENDS ${CMAKE_SOURCE_DIR}/vial/vial.json ${CMAKE_SOURCE_DIR}/vial/gen_vial_definition.py
  VERBATIM)
add_custom_target(vial_definition DEPENDS ${GEN_DIR}/vial_definition.h)

set(LDSCRIPT ${CMAKE_SOURCE_DIR}/platform/rc1.ld)
set(TUSB ${CMAKE_SOURCE_DIR}/third_party/tinyusb/src)

set(PLATFORM_SRC
  platform/board.c
  platform/bt.c
  platform/clock.c
  platform/flash.c
  platform/handoff.c
  platform/power.c
  platform/scan.c
  platform/startup.c
  platform/time.c
)
set(LIBC_SRC platform/libc_min.c)
set(CORE_SRC
  core/bt_radio.c
  core/button.c
  core/calib.c
  core/charger.c
  core/crc16.c
  core/gauge.c
  core/journal.c
  core/keymap.c
  core/keys.c
  core/ansi.c
  core/led.c
  core/main.c
  core/matrix.c
  core/report.c
  core/scan_seq.c
  core/topre.c
  core/vendor.c
)
set(USB_SRC
  usb/hid_class.c
  usb/usb_app.c
  usb/usb_descriptors.c
)
set(VIAL_SRC)
if(RC1_VIAL)
  set(VIAL_SRC vial/vial.c vial/vial_store.c)
endif()
# FreeRTOS-Kernel is a submodule (as ikarosu) but not built: the image is a super-loop.
set(TUSB_SRC
  ${TUSB}/tusb.c
  ${TUSB}/common/tusb_fifo.c
  ${TUSB}/device/usbd.c
  ${TUSB}/portable/st/stm32_fsdev/dcd_stm32_fsdev.c
  ${TUSB}/portable/st/stm32_fsdev/fsdev_common.c
)

add_executable(ikarosu-rc1.elf ${PLATFORM_SRC} ${LIBC_SRC} ${CORE_SRC} ${USB_SRC} ${VIAL_SRC} ${TUSB_SRC})
add_dependencies(ikarosu-rc1.elf vial_definition)
target_include_directories(ikarosu-rc1.elf PRIVATE platform core usb vial ${GEN_DIR} ${TUSB})
target_compile_definitions(ikarosu-rc1.elf PRIVATE
  STM32L433xx ${RC1_USB_DEF} RC1_TOPRE_VERSION=${RC1_TOPRE_VERSION}u)

# Cortex-M4 without the FPU (soft float): nothing here needs floating point, and no CPACR set-up is assumed.
set(CPU_FLAGS -mcpu=cortex-m4 -mthumb -mfloat-abi=soft)
target_compile_options(ikarosu-rc1.elf PRIVATE
  ${CPU_FLAGS} -Os -g -std=gnu11 -ffunction-sections -fdata-sections -ffreestanding -fno-common -Wall -Wextra)
set_source_files_properties(${LIBC_SRC} PROPERTIES COMPILE_OPTIONS "-fno-builtin;-fno-tree-loop-distribute-patterns")
set_source_files_properties(${TUSB_SRC} PROPERTIES COMPILE_OPTIONS
  "-Wno-unused-parameter;-Wno-sign-compare;-Wno-cast-align;-Wno-missing-field-initializers;-Wno-type-limits")
target_link_options(ikarosu-rc1.elf PRIVATE
  ${CPU_FLAGS} -nostartfiles -nodefaultlibs -T${LDSCRIPT}
  -Wl,--gc-sections -Wl,-Map=${CMAKE_BINARY_DIR}/ikarosu-rc1.map -Wl,--print-memory-usage)
target_link_libraries(ikarosu-rc1.elf PRIVATE gcc)
set_target_properties(ikarosu-rc1.elf PROPERTIES LINK_DEPENDS ${LDSCRIPT})

add_custom_command(TARGET ikarosu-rc1.elf POST_BUILD
  COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:ikarosu-rc1.elf> ${CMAKE_BINARY_DIR}/ikarosu-rc1.bin
  COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/fw_size.py $<TARGET_FILE:ikarosu-rc1.elf> ${CMAKE_BINARY_DIR}/ikarosu-rc1.bin
  VERBATIM)
