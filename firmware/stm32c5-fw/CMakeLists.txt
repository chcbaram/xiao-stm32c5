cmake_minimum_required(VERSION 3.13)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE INTERNAL "")
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/tools")
include(arm-none-eabi-gcc)


# 프로젝트 이름은 최종 출력 파일 이름으로 사용된다.
#
set(PRJ_NAME stm32c5-fw)

project(${PRJ_NAME}
  LANGUAGES ASM C CXX
)

set(EXECUTABLE ${PRJ_NAME}.elf)

# 앱이 놓이는 주소 (링커 스크립트와 같아야 한다). UF2 를 만들 때 쓴다.
#   로드맵 20~41: 0x08008000 (TinyUF2 가 바로 점프), 42~: 0x0801A000
set(FW_FLASH_ADDR 0x0801A000)     # 앱 (42). TAG 페이지는 바로 앞 0x0801_8000
set(FW_TAG_ADDR   0x08018000)

set(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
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


# 지정한 폴더에 있는 파일만 포함한다.
#
file(GLOB SRC_FILES CONFIGURE_DEPENDS
  src/*.c
  src/ap/*.c
  src/bsp/*.c
  src/bsp/device/*.c
  src/bsp/startup/*.c
  src/bsp/rtos/*.c

  # FreeRTOS (CMSIS-RTOS v2, Cortex-M33 non-secure, heap_4) - 비재귀 glob
  src/lib/FreeRTOS/Source/*.c
  src/lib/FreeRTOS/Source/portable/GCC/ARM_CM33_NTZ/non_secure/*.c
  src/lib/FreeRTOS/Source/CMSIS_RTOS_V2/*.c
  src/lib/FreeRTOS/Source/portable/MemMang/heap_4.c

  # TinyUSB 장치 스택 + CDC + STM32 FSDEV 포트 (22) - 호스트 쪽 파일은 넣지 않는다
  src/lib/tinyusb/src/tusb.c
  src/lib/tinyusb/src/common/*.c
  src/lib/tinyusb/src/device/*.c
  src/lib/tinyusb/src/class/cdc/cdc_device.c
  src/lib/tinyusb/src/portable/st/stm32_fsdev/dcd_stm32_fsdev.c
  src/lib/tinyusb/src/portable/st/stm32_fsdev/fsdev_common.c
)

# 하위폴더에 있는 파일까지 포함한다.
#
file(GLOB_RECURSE SRC_FILES_RECURSE CONFIGURE_DEPENDS
  src/ap/*.c
  src/common/*.c
  src/hw/*.c
)

# ST HAL2: hal_conf 의 USE_HAL_*_MODULE 로 켠 것만 실제로 컴파일된다.
#
file(GLOB_RECURSE SRC_FILES_HAL CONFIGURE_DEPENDS
  src/lib/ST/stm32c5xx_drivers/hal/*.c
  src/lib/ST/stm32c5xx_drivers/os_port/no_os/*.c
  src/lib/ST/stm32c5xx_drivers/utils/i2c_timing/*.c   # TIMINGR 계산 (31)
)


add_executable(${EXECUTABLE}
  ${SRC_FILES}
  ${SRC_FILES_RECURSE}
  ${SRC_FILES_HAL}
)

target_include_directories(${EXECUTABLE} PRIVATE
  src
  src/ap
  src/ap/modules
  src/bsp
  src/bsp/device
  src/bsp/rtos
  src/common
  src/common/core
  src/common/hw/include
  src/hw
  src/hw/driver
  src/hw/driver/usb
  src/hw/driver/usb/tinyusb
  src/lib

  # TinyUSB
  src/lib/tinyusb/src

  src/lib/ST/CMSIS/Include
  src/lib/ST/CMSIS/Device/ST/STM32C5xx/Include
  src/lib/ST/stm32c5xx_drivers/ll
  src/lib/ST/stm32c5xx_drivers/hal
  src/lib/ST/stm32c5xx_drivers/os_port/no_os
  src/lib/ST/stm32c5xx_drivers/utils/i2c_timing

  # FreeRTOS
  src/lib/FreeRTOS/Source/include
  src/lib/FreeRTOS/Source/CMSIS_RTOS_V2
  src/lib/FreeRTOS/Source/portable/GCC/ARM_CM33_NTZ/non_secure
)

target_compile_definitions(${EXECUTABLE} PRIVATE
  -DSTM32C5A3xx
  -DUSE_HAL_DRIVER
  -DUSE_EXTERNAL_ENV
  -DUSE_FULL_ASSERT
)

target_compile_options(${EXECUTABLE} PRIVATE
  -fmacro-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}/=     # assert 의 __FILE__ 에 PC 경로를 남기지 않는다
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
  -Og
)

# 벤더 코드는 경고를 줄인다 (고치지 않으므로)
set_source_files_properties(${SRC_FILES_HAL}
  PROPERTIES COMPILE_OPTIONS "-w"
)

target_link_options(${EXECUTABLE} PRIVATE
  -T${CMAKE_CURRENT_SOURCE_DIR}/src/bsp/ldscript/stm32c5-fw.ld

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


# UF2 (42~): TAG 페이지 + 앱을 한 UF2 로 만들어 TinyUF2 드라이브 XIAOC5BOOT 에 복사한다.
#   mkfwtag.py : stm32c5-fw.bin → stm32c5-fw-tag.bin (0x0801_8000 TAG 8 KB + 0x0801_A000 앱)
#   mkuf2.py   : stm32c5-fw-tag.bin → stm32c5-fw.uf2 (0x0801_8000 부터). 부트로더 자리는 건드리지 않는다
#   flash-uf2 는 드라이브가 없으면 1200 bps 터치로 TinyUF2 에 보내고(44) UF2_WAIT 초 동안 기다린다.
#
set(UF2_WAIT 30 CACHE STRING "XIAOC5BOOT 드라이브를 기다릴 초")

add_custom_target(uf2
  COMMAND ${Python3_EXECUTABLE} ${REPO_ROOT}/tools/mkfwtag.py ${PRJ_NAME}.bin --addr ${FW_FLASH_ADDR}
  COMMAND ${SERIAL_PYTHON} ${REPO_ROOT}/tools/mkuf2.py
          ${PRJ_NAME}-tag.bin --addr ${FW_TAG_ADDR} -o ${PRJ_NAME}.uf2
  DEPENDS ${EXECUTABLE}
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  COMMENT "Make ${PRJ_NAME}.uf2 (TAG + app)"
)

add_custom_target(flash-uf2
  COMMAND ${Python3_EXECUTABLE} ${REPO_ROOT}/tools/mkfwtag.py ${PRJ_NAME}.bin --addr ${FW_FLASH_ADDR}
  COMMAND ${SERIAL_PYTHON} ${REPO_ROOT}/tools/mkuf2.py
          ${PRJ_NAME}-tag.bin --addr ${FW_TAG_ADDR} -o ${PRJ_NAME}.uf2 --deploy --wait ${UF2_WAIT}
  DEPENDS ${EXECUTABLE}
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  COMMENT "Copy ${PRJ_NAME}.uf2 (TAG + app) to XIAOC5BOOT"
  USES_TERMINAL
)

# USB CDC 1 로 부트로더를 거쳐 기록 (43~). 앱이 돌고 있으면 FW_UPDATE 로 부트로더로 넘긴다.
# 리셋 버튼이 필요 없다. 부트로더가 TAG 를 쓴다 (bin 은 TAG 없는 것).
add_custom_target(flash-cdc
  COMMAND ${SERIAL_PYTHON} ${REPO_ROOT}/tools/download.py ${PRJ_NAME}.bin
  DEPENDS ${EXECUTABLE}
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  COMMENT "Download ${PRJ_NAME}.bin over USB CDC (bootloader)"
  USES_TERMINAL
)
