cmake_minimum_required(VERSION 3.13)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE INTERNAL "")
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../stm32c5-fw/tools")
include(arm-none-eabi-gcc)


# 프로젝트 이름은 최종 출력 파일 이름으로 사용된다.
#
set(PRJ_NAME stm32c5-boot)


project(${PRJ_NAME}
  LANGUAGES ASM C CXX
)


set(EXECUTABLE ${PRJ_NAME}.elf)


#-------------------------------------------------------------------------------
# 부트로더 (41): TinyUF2 가 점프하는 0x0800_8000 에 64 KB. RTOS 없음 (40 1절).
#
# 앱(stm32c5-fw)과 같은 드라이버를 쓰므로 소스를 복사하지 않고 경로로 가져온다 (12 4절).
#   - 이 폴더 : main · ap · hw(hw.c, hw.h, hw_def.h) · 링커 스크립트
#   - 앱 폴더 : bsp · 장치 파일 · 드라이버 · common · lib
#
# 인클루드는 이 폴더를 먼저 둔다. 그래서 드라이버가 부르는 hw_def.h 는 부트로더 것이 잡힌다.
# 앱의 src/hw · src/ap 는 인클루드에 넣지 않는다 (hw.h · hw_def.h · ap.h 가 겹친다).
#-------------------------------------------------------------------------------
set(FW_DIR    ${CMAKE_CURRENT_SOURCE_DIR}/../stm32c5-fw/src)
set(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

# 부트로더가 놓이는 주소 (링커 스크립트와 같아야 한다)
set(FW_FLASH_ADDR 0x08008000)

find_package(Python3 REQUIRED COMPONENTS Interpreter)


file(GLOB_RECURSE SRC_FILES CONFIGURE_DEPENDS
  src/*.c
  )

# 앱과 같이 쓰는 소스. 드라이버를 더할 때 hw_def.h 의 _USE_HW_* 와 짝을 맞춘다.
#
set(FW_SRC_FILES
  ${FW_DIR}/bsp/bsp.c
  ${FW_DIR}/bsp/handoff.c
  ${FW_DIR}/bsp/device/stm32c5xx_it.c
  ${FW_DIR}/bsp/device/syscalls.c
  ${FW_DIR}/bsp/device/sysmem.c
  ${FW_DIR}/bsp/device/system_stm32c5xx.c
  ${FW_DIR}/bsp/startup/startup_stm32c5a3xx.c

  ${FW_DIR}/hw/driver/led.c
  ${FW_DIR}/hw/driver/reset.c
  ${FW_DIR}/hw/driver/flash.c
  ${FW_DIR}/hw/driver/qspi.c
  ${FW_DIR}/hw/driver/uart.c
  ${FW_DIR}/hw/driver/cdc.c
  ${FW_DIR}/hw/driver/log.c
  ${FW_DIR}/hw/driver/hw_info.c
  ${FW_DIR}/hw/driver/usb/usb.c
  ${FW_DIR}/hw/driver/usb/tinyusb/usb_descriptors.c

  ${FW_DIR}/common/hw/src/cli.c
  ${FW_DIR}/common/hw/src/swtimer.c

  ${FW_DIR}/ap/modules/module.c
  )

file(GLOB FW_CORE_FILES CONFIGURE_DEPENDS
  ${FW_DIR}/common/core/*.c
  )

# TinyUSB 장치 스택 + CDC + STM32 FSDEV 포트 (OS 없음)
file(GLOB TUSB_FILES CONFIGURE_DEPENDS
  ${FW_DIR}/lib/tinyusb/src/tusb.c
  ${FW_DIR}/lib/tinyusb/src/common/*.c
  ${FW_DIR}/lib/tinyusb/src/device/*.c
  ${FW_DIR}/lib/tinyusb/src/class/cdc/cdc_device.c
  ${FW_DIR}/lib/tinyusb/src/portable/st/stm32_fsdev/dcd_stm32_fsdev.c
  ${FW_DIR}/lib/tinyusb/src/portable/st/stm32_fsdev/fsdev_common.c
  )

# ST HAL2: hal_conf 의 USE_HAL_*_MODULE 로 켠 것만 실제로 컴파일된다 (앱과 같은 hal_conf)
file(GLOB_RECURSE SRC_FILES_HAL CONFIGURE_DEPENDS
  ${FW_DIR}/lib/ST/stm32c5xx_drivers/hal/*.c
  ${FW_DIR}/lib/ST/stm32c5xx_drivers/os_port/no_os/*.c
  )


add_executable(${EXECUTABLE}
  ${SRC_FILES}
  ${FW_SRC_FILES}
  ${FW_CORE_FILES}
  ${TUSB_FILES}
  ${SRC_FILES_HAL}
  )


target_include_directories(${EXECUTABLE} PRIVATE
  src
  src/ap
  src/hw

  ${FW_DIR}/ap/modules
  ${FW_DIR}/bsp
  ${FW_DIR}/bsp/device
  ${FW_DIR}/common
  ${FW_DIR}/common/core
  ${FW_DIR}/common/hw/include
  ${FW_DIR}/hw/driver
  ${FW_DIR}/hw/driver/usb
  ${FW_DIR}/hw/driver/usb/tinyusb
  ${FW_DIR}/lib

  ${FW_DIR}/lib/tinyusb/src
  ${FW_DIR}/lib/ST/CMSIS/Include
  ${FW_DIR}/lib/ST/CMSIS/Device/ST/STM32C5xx/Include
  ${FW_DIR}/lib/ST/stm32c5xx_drivers/ll
  ${FW_DIR}/lib/ST/stm32c5xx_drivers/hal
  ${FW_DIR}/lib/ST/stm32c5xx_drivers/os_port/no_os
  )

target_compile_definitions(${EXECUTABLE} PRIVATE
  -DSTM32C5A3xx
  -DUSE_HAL_DRIVER
  -DUSE_EXTERNAL_ENV
  -DCFG_TUSB_OS=OPT_OS_NONE       # tusb_config.h 의 기본(FreeRTOS)을 덮는다
  )

target_compile_options(${EXECUTABLE} PRIVATE
  -mcpu=cortex-m33
  -mthumb
  -mfpu=fpv5-sp-d16
  -mfloat-abi=hard

  -fdata-sections
  -ffunction-sections

  -fstack-usage
  -Wmissing-field-initializers
  -Wuninitialized

  -Wall
  -g3
  -Os
  )

# 벤더 코드는 경고를 줄인다 (고치지 않으므로)
set_source_files_properties(${SRC_FILES_HAL}
  PROPERTIES COMPILE_OPTIONS "-w"
  )

target_link_options(${EXECUTABLE} PRIVATE
  -T${CMAKE_CURRENT_SOURCE_DIR}/src/bsp/ldscript/${PRJ_NAME}.ld
  -mcpu=cortex-m33
  -mthumb
  -mfpu=fpv5-sp-d16
  -mfloat-abi=hard
  -specs=nano.specs
  -lc
  -lm
  -Wl,-Map=${PRJ_NAME}.map,--cref
  -Wl,--gc-sections
  -Wl,--no-warn-rwx-segments
  -Wl,--print-memory-usage
  )

add_custom_command(TARGET ${EXECUTABLE}
  POST_BUILD
  COMMAND ${CMAKE_OBJCOPY} -O binary ${EXECUTABLE} ${PRJ_NAME}.bin
  COMMAND ${CMAKE_OBJCOPY} -O ihex   ${EXECUTABLE} ${PRJ_NAME}.hex
  COMMENT "Make bin, hex"
  )


# UF2: 부트로더는 UF2 로만 설치 · 고친다 (40 1절). 리셋 두 번 → XIAOC5BOOT 에 복사.
#
set(UF2_WAIT 30 CACHE STRING "XIAOC5BOOT 드라이브를 기다릴 초")

add_custom_target(uf2
  COMMAND ${Python3_EXECUTABLE} ${REPO_ROOT}/tools/mkuf2.py
          ${PRJ_NAME}.bin --addr ${FW_FLASH_ADDR} -o ${PRJ_NAME}.uf2
  DEPENDS ${EXECUTABLE}
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  COMMENT "Make ${PRJ_NAME}.uf2"
  )

add_custom_target(flash-uf2
  COMMAND ${Python3_EXECUTABLE} ${REPO_ROOT}/tools/mkuf2.py
          ${PRJ_NAME}.bin --addr ${FW_FLASH_ADDR} -o ${PRJ_NAME}.uf2 --deploy --wait ${UF2_WAIT}
  DEPENDS ${EXECUTABLE}
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  COMMENT "Copy ${PRJ_NAME}.uf2 to XIAOC5BOOT"
  USES_TERMINAL
  )
