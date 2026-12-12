cmake_minimum_required(VERSION 3.13)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE INTERNAL "")
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/tools")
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
# 앱(stm32c5-fw)과 독립된 프로젝트다. 드라이버 · bsp · common · lib 를 이 폴더에 복사해 가진다
# (사용자 결정, 2026-12-12). 앱 소스를 고쳐도 부트로더는 바뀌지 않는다 (12 4절).
#-------------------------------------------------------------------------------
set(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

# 부트로더가 놓이는 주소 (링커 스크립트와 같아야 한다)
set(FW_FLASH_ADDR 0x08008000)

find_package(Python3 REQUIRED COMPONENTS Interpreter)

# 보드와 시리얼로 말하는 도구(download.py, mkuf2.py 의 1200 bps 터치)는 pyserial 이 있는 python 으로 (44).
# find_package 가 고른 python 에 pyserial 이 없으면 PATH 의 python3 들을 차례로 본다.
set(SERIAL_PYTHON ${Python3_EXECUTABLE})
execute_process(COMMAND ${Python3_EXECUTABLE} -c "import serial" RESULT_VARIABLE _ser_ret OUTPUT_QUIET ERROR_QUIET)
if(NOT _ser_ret EQUAL 0)
  find_program(_py_path NAMES python3 PATHS /usr/bin NO_CACHE)
  foreach(_py ${_py_path} /usr/bin/python3)
    execute_process(COMMAND ${_py} -c "import serial" RESULT_VARIABLE _ser_ret OUTPUT_QUIET ERROR_QUIET)
    if(_ser_ret EQUAL 0)
      set(SERIAL_PYTHON ${_py})
      break()
    endif()
  endforeach()
endif()
message(STATUS "python (serial tools): ${SERIAL_PYTHON}")


# 이 프로젝트의 소스 (lib 는 아래에서 골라 넣는다)
file(GLOB SRC_FILES CONFIGURE_DEPENDS
  src/*.c
  src/bsp/*.c
  src/bsp/device/*.c
  src/bsp/startup/*.c
  )

file(GLOB_RECURSE SRC_FILES_RECURSE CONFIGURE_DEPENDS
  src/ap/*.c
  src/common/*.c
  src/hw/*.c
  )

# TinyUSB 장치 스택 + CDC + STM32 FSDEV 포트 (OS 없음)
file(GLOB TUSB_FILES CONFIGURE_DEPENDS
  src/lib/tinyusb/src/tusb.c
  src/lib/tinyusb/src/common/*.c
  src/lib/tinyusb/src/device/*.c
  src/lib/tinyusb/src/class/cdc/cdc_device.c
  src/lib/tinyusb/src/portable/st/stm32_fsdev/dcd_stm32_fsdev.c
  src/lib/tinyusb/src/portable/st/stm32_fsdev/fsdev_common.c
  )

# ST HAL2: hal_conf 의 USE_HAL_*_MODULE 로 켠 것만 실제로 컴파일된다
file(GLOB_RECURSE SRC_FILES_HAL CONFIGURE_DEPENDS
  src/lib/ST/stm32c5xx_drivers/hal/*.c
  src/lib/ST/stm32c5xx_drivers/os_port/no_os/*.c
  )


add_executable(${EXECUTABLE}
  ${SRC_FILES}
  ${SRC_FILES_RECURSE}
  ${TUSB_FILES}
  ${SRC_FILES_HAL}
  )


target_include_directories(${EXECUTABLE} PRIVATE
  src
  src/ap
  src/hw

  src/ap/modules
  src/bsp
  src/bsp/device
  src/common
  src/common/core
  src/common/hw/include
  src/hw/driver
  src/hw/driver/usb
  src/hw/driver/usb/tinyusb
  src/lib

  src/lib/tinyusb/src
  src/lib/ST/CMSIS/Include
  src/lib/ST/CMSIS/Device/ST/STM32C5xx/Include
  src/lib/ST/stm32c5xx_drivers/ll
  src/lib/ST/stm32c5xx_drivers/hal
  src/lib/ST/stm32c5xx_drivers/os_port/no_os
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
  COMMAND ${SERIAL_PYTHON} ${REPO_ROOT}/tools/mkuf2.py
          ${PRJ_NAME}.bin --addr ${FW_FLASH_ADDR} -o ${PRJ_NAME}.uf2
  DEPENDS ${EXECUTABLE}
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  COMMENT "Make ${PRJ_NAME}.uf2"
  )

add_custom_target(flash-uf2
  COMMAND ${SERIAL_PYTHON} ${REPO_ROOT}/tools/mkuf2.py
          ${PRJ_NAME}.bin --addr ${FW_FLASH_ADDR} -o ${PRJ_NAME}.uf2 --deploy --wait ${UF2_WAIT}
  DEPENDS ${EXECUTABLE}
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  COMMENT "Copy ${PRJ_NAME}.uf2 to XIAOC5BOOT"
  USES_TERMINAL
  )
