# Arm GNU Toolchain (arm-none-eabi-gcc) 툴체인 파일
#
# PATH 에서 찾는다. 다른 곳에 두었으면 ARM_TOOLCHAIN_DIR 환경 변수로 알려 준다.
#   macOS: brew install --cask gcc-arm-embedded  (또는 /opt/homebrew/bin)

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR ARM)

find_program(ARM_GCC
  NAMES arm-none-eabi-gcc arm-none-eabi-gcc.exe
  HINTS ENV ARM_TOOLCHAIN_DIR
  PATH_SUFFIXES bin
  DOC "arm-none-eabi-gcc"
)

if(NOT ARM_GCC)
  message(FATAL_ERROR "arm-none-eabi-gcc 를 찾지 못했다. PATH 에 넣거나 ARM_TOOLCHAIN_DIR 을 설정한다")
endif()

get_filename_component(TOOLCHAIN_PATH "${ARM_GCC}" DIRECTORY)
set(TOOLCHAIN_PREFIX "${TOOLCHAIN_PATH}/arm-none-eabi-")

if(WIN32)
  set(TOOLCHAIN_EXT ".exe")
else()
  set(TOOLCHAIN_EXT "")
endif()

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_C_COMPILER   "${TOOLCHAIN_PREFIX}gcc${TOOLCHAIN_EXT}" CACHE FILEPATH "C Compiler path")
set(CMAKE_ASM_COMPILER "${CMAKE_C_COMPILER}")
set(CMAKE_CXX_COMPILER "${TOOLCHAIN_PREFIX}g++${TOOLCHAIN_EXT}" CACHE FILEPATH "C++ Compiler path")
set(CMAKE_OBJCOPY      "${TOOLCHAIN_PREFIX}objcopy${TOOLCHAIN_EXT}" CACHE INTERNAL "objcopy tool")
set(CMAKE_SIZE_UTIL    "${TOOLCHAIN_PREFIX}size${TOOLCHAIN_EXT}" CACHE INTERNAL "size tool")

set(CMAKE_C_STANDARD    11)
set(CMAKE_CXX_STANDARD  17)

set(CMAKE_C_COMPILER_FORCED TRUE)
set(CMAKE_CXX_COMPILER_FORCED TRUE)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
