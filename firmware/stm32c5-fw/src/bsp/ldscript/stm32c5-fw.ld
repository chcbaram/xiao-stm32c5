/*
 * stm32c5-fw 링커 스크립트 — XIAO STM32C5 (STM32C5A3CG, 플래시 1 MB, SRAM 256 KB)
 *
 * NUCLEO-C5A3ZG stm32c5-ai 의 STM32C5A3xx_FLASH.ld 에서 가져와 주소만 바꿨다.
 */

/* Entry Point */
ENTRY(Reset_Handler)

/* Highest address of the user mode stack */
_estack = ORIGIN(RAM) + LENGTH(RAM); /* end of "RAM" Ram type memory */
__StackTop = _estack;
_noinit_end = ORIGIN(NO_INIT) + LENGTH(NO_INIT);

_Min_Heap_Size = 0x200;      /* required amount of heap  */
_Min_Stack_Size = 0x400; /* required amount of stack */


/* Memories definition
 *
 * 0x0800_8000 ~ 0x0801_7FFF 는 우리 부트로더(stm32c5-boot), 0x0801_8000 은 TAG 페이지(8 KB).
 * 앱은 0x0801_A000 부터 (42). 부트로더가 TAG 를 확인하고 여기로 점프한다.
 * 0x0800_0000 ~ 0x0800_7FFF 는 TinyUF2 다. 절대 이 범위로 링크하지 않는다.
 * 끝은 저장 영역(0x080F_C000) 앞까지 (02-memory-map.md).
 *
 * NO_INIT 은 RAM 위쪽에 둔다 (24). NUCLEO 처럼 맨 앞(0x2000_0000)에 두었더니 리셋 때마다
 * TinyUF2 가 그 자리를 자기 .data · .bss 로 덮었다. 22 의 무늬 시험에서
 * 0x2001_7E00 ~ 0x2003_FC00 은 그대로 남았다 (02-memory-map.md 4절).
 *
 *   0x2000_0000 ~ 0x2003_E000  RAM 248 KB (.data · .bss · 힙 · MSP 스택은 맨 위에서 아래로)
 *   0x2003_E000 ~ 0x2003_FC00  NO_INIT 7 KB (handoff · 폴트 기록 · ram 시험)
 *   0x2003_FC00 ~ 0x2004_0000  비워 둔다 (22 에서 재지 못한 1 KB, 24 의 ram 시험으로 잰다)
 */
MEMORY
{
  RAM       (xrw) : ORIGIN = 0x20000000, LENGTH = 0x3E000
  NO_INIT   (xrw) : ORIGIN = 0x2003E000, LENGTH = 0x1C00

  VECTOR     (rx) : ORIGIN = 0x0801A000, LENGTH = 1K
  VER        (rx) : ORIGIN = 0x0801A400, LENGTH = 1K
  FLASH      (rx) : ORIGIN = 0x0801A800, LENGTH = 0x080FC000 - 0x0801A800
}

/* Sections */
SECTIONS
{
  .fw_flash_begin :
  {
    _fw_flash_begin = .;
  } >VECTOR

  /* The startup code into "FLASH" Rom type memory */
  .isr_vector :
  {
    KEEP(*(.vectors)) /* Startup code */
  } >VECTOR

  .version :
  {
    . = ALIGN(4);
    KEEP(*(.version))
    . = ALIGN(4);
  } >VER

  /* The program code and other data into "FLASH" Rom type memory */
  .text :
  {
    . = ALIGN(4);
    *(.text)           /* .text sections (code) */
    *(.text*)          /* .text* sections (code) */
    *(.glue_7)         /* glue arm to thumb code */
    *(.glue_7t)        /* glue thumb to arm code */
    *(.eh_frame)

    KEEP (*(.init))
    KEEP (*(.fini))

    . = ALIGN(4);
    _etext = .;        /* define a global symbols at end of code */
  } >FLASH

  /* Constant data into "FLASH" Rom type memory */
  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)         /* .rodata sections (constants, strings, etc.) */
    *(.rodata*)        /* .rodata* sections (constants, strings, etc.) */
    . = ALIGN(4);
  } >FLASH

  /* 모듈 등록 테이블 (MODULE_DEF, const 라 플래시에 그대로 둔다) */
  .module :
  {
    . = ALIGN(4);
    _smodule = .;
    KEEP (*(.module))
    KEEP (*(.module*))
    _emodule = .;
  } >FLASH

  .ARM.extab : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    *(.ARM.extab* .gnu.linkonce.armextab.*)
    . = ALIGN(4);
  } >FLASH

  .ARM : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
    . = ALIGN(4);
  } >FLASH

  .preinit_array : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
    . = ALIGN(4);
  } >FLASH

  .init_array : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
    . = ALIGN(4);
  } >FLASH

  .fini_array : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
    . = ALIGN(4);
  } >FLASH


  .copy.table (READONLY) :
  {
    . = ALIGN(8);
    __copy_table_start__ = .;
    LONG(LOADADDR(.data));
    LONG (ADDR(.data));
    LONG (SIZEOF(.data) / 4);
    __copy_table_end__ = .;
  } > FLASH

  .zero.table (READONLY) :
  {
    . = ALIGN(8);
    __zero_table_start__ = .;
    LONG (ADDR(.bss));
    LONG (SIZEOF(.bss) / 4);
    __zero_table_end__ = .;
  } > FLASH


  /* Used by the startup to initialize data */
  _sidata = LOADADDR(.data);

  /* Initialized data sections into "RAM" Ram type memory */
  .data :
  {
    . = ALIGN(8);
    _sdata = .;        /* create a global symbol at data start */
    *(.data)           /* .data sections */
    *(.data*)          /* .data* sections */
    *(.RamFunc)        /* .RamFunc sections */
    *(.RamFunc*)       /* .RamFunc* sections */

    . = ALIGN(8);
    _edata = .;        /* define a global symbol at data end */

  } >RAM AT> FLASH

  /* Uninitialized data section into "RAM" Ram type memory */
  . = ALIGN(4);
  .bss :
  {
    /* This is used by the startup in order to initialize the .bss section */
    _sbss = .;         /* define a global symbol at bss start */
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)

    . = ALIGN(4);
    _ebss = .;         /* define a global symbol at bss end */
    __bss_end__ = _ebss;
  } >RAM

  /* User_heap_stack section, used to check that there is enough "RAM" Ram  type memory left */
  ._user_heap_stack :
  {
    . = ALIGN(8);
    PROVIDE ( end = . );
    PROVIDE ( _end = . );
    . = . + _Min_Heap_Size;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);

    __StackLimit = .;

  } >RAM

  /* .stack (NOLOAD) :
  {
    . = ALIGN(8);
    __StackLimit = .;
    . += STACK_SIZE;
    . = ALIGN(8);
    __StackTop = .;
    _estack = .;
    __stack = .;
  } > RAM */

  .noinit(NOLOAD) :
  {
    . = ALIGN(4);
    _snoinit = .;
    KEEP(*(.noinit))
    . = ALIGN(4);
    _enoinit = .;
  } >NO_INIT

  .fw_flash_end :
  {
    _fw_flash_end = .;
  } >FLASH

  _fw_flash_size = _fw_flash_end - _fw_flash_begin;   /* firm_ver_t.firm_size (42) */

  /* Remove information from the compiler libraries */
  /DISCARD/ :
  {
    libc.a ( * )
    libm.a ( * )
    libgcc.a ( * )
  }

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
