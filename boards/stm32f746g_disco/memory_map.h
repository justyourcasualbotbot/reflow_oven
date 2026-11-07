/*
 * boards/stm32f746g_disco/memory_map.h — STM32F746G-DISCO memory map.
 *
 * !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
 * PROVISIONAL — VERIFY against the STM32F746xx datasheet (DS10912) and
 * reference manual (RM0385) in a later task before relying on these values.
 * Checked once, in code review of the board-support task; every value below
 * carries a VERIFY marker until then.
 * !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
 *
 * The linker script (stm32f746xx_flash.ld) uses the same values; keep the
 * two files in sync when the values are verified.
 */

#ifndef MEMORY_MAP_H
#define MEMORY_MAP_H

/* Internal flash — 1 MB @ 0x08000000. VERIFY */
#define MEMORY_MAP_FLASH_BASE 0x08000000UL
#define MEMORY_MAP_FLASH_SIZE (1UL * 1024UL * 1024UL) /* 1 MB — VERIFY */

/* DTCM RAM — 64 KB @ 0x20000000 (fast data, not used by the default layout). VERIFY */
#define MEMORY_MAP_DTCM_BASE 0x20000000UL
#define MEMORY_MAP_DTCM_SIZE (64UL * 1024UL) /* 64 KB — VERIFY */

/* SRAM1 — 240 KB @ 0x20010000 (default data/bss/heap/stack RAM). VERIFY */
#define MEMORY_MAP_SRAM1_BASE 0x20010000UL
#define MEMORY_MAP_SRAM1_SIZE (240UL * 1024UL) /* 240 KB — VERIFY */

/* Derived: initial stack pointer sits at the top of SRAM1. VERIFY */
#define MEMORY_MAP_SRAM1_END (MEMORY_MAP_SRAM1_BASE + MEMORY_MAP_SRAM1_SIZE)

#endif /* MEMORY_MAP_H */
