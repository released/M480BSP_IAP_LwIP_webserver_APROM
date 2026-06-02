#ifndef __MEMORY_MAP_H__
#define __MEMORY_MAP_H__

/*
 * Single source of truth for M487JIDAE flash/SRAM layout.
 *
 * Keep the following items aligned with this header:
 * 1. IAP_LwIP Keil RO-base/RW-base
 * 2. IAP_LwIP Keil scatter file size
 * 3. AP Keil RO-base/RW-base
 * 4. AP Keil checksum_config.cmd
 *
 * Current measured boot image size:
 *   Load image = 91496 bytes (Code + RO + RW)
 *   This fits within a 96KB boot region with 6808 bytes margin.
 *
 * Current project layout:
 *   APROM total : 0x00000000 - 0x0007FFFF (512KB)
 *   Boot region : 0x00000000 - 0x0001FFFF (128KB)
 *   APP region  : 0x00020000 - 0x0007FFFF (384KB)
 *   APP CRC32   : 0x0007FFFC - 0x0007FFFF
 *
 * Current IRAM layout used by APP validation:
 *   SRAM total  : 0x20000000 - 0x20027FFF (160KB)
 *
 * Example split settings:
 *
 * 1. Boot = 96KB, APP = 416KB
 *    - BOOT_SIZE_BYTES  = 0x00018000
 *    - BOOT_END_ADDR    = 0x00018000
 *    - APP_START_ADDR   = 0x00018000
 *    - APP_SIZE_BYTES   = 0x00068000
 *    - APP_END_ADDR     = 0x00080000
 *    - APP_CHECKSUM_ADDR= 0x0007FFFC
 *    - IAP_LwIP/Keil/IAP_ExeInSRAM.sct:
 *        LR_BOOT size    = 0x00018000
 *    - AP Keil RO-base   = 0x00018000
 *    - AP Keil RO-size   = 0x00068000
 *    - AP/Keil/checksum_config.cmd:
 *        APP_START=0x18000
 *        APP_SIZE=0x68000
 *        CRC_ADDR=0x7FFFC
 *
 * 2. Boot = 128KB, APP = 384KB
 *    - BOOT_SIZE_BYTES  = 0x00020000
 *    - BOOT_END_ADDR    = 0x00020000
 *    - APP_START_ADDR   = 0x00020000
 *    - APP_SIZE_BYTES   = 0x00060000
 *    - APP_END_ADDR     = 0x00080000
 *    - APP_CHECKSUM_ADDR= 0x0007FFFC
 *    - IAP_LwIP/Keil/IAP_ExeInSRAM.sct:
 *        LR_BOOT size    = 0x00020000
 *    - AP Keil RO-base   = 0x00020000
 *    - AP Keil RO-size   = 0x00060000
 *    - AP/Keil/checksum_config.cmd:
 *        APP_START=0x20000
 *        APP_SIZE=0x60000
 *        CRC_ADDR=0x7FFFC
 */

#define SRAM_BASE_ADDR                   (0x20000000UL)
#define SRAM_SIZE_BYTES                  (0x00028000UL)
#define SRAM_END_ADDR                    (SRAM_BASE_ADDR + SRAM_SIZE_BYTES)

#define APROM_BASE_ADDR                  (0x00000000UL)
#define APROM_SIZE_BYTES                 (0x00080000UL)
#define APROM_END_ADDR                   (APROM_BASE_ADDR + APROM_SIZE_BYTES)

#define BOOT_START_ADDR                  (APROM_BASE_ADDR)
#define BOOT_SIZE_BYTES                  (0x00020000UL)
#define BOOT_END_ADDR                    (BOOT_START_ADDR + BOOT_SIZE_BYTES)

#define APP_START_ADDR                   (BOOT_END_ADDR)
#define APP_SIZE_BYTES                   (APROM_END_ADDR - APP_START_ADDR)
#define APP_END_ADDR                     (APP_START_ADDR + APP_SIZE_BYTES)
#define APP_CHECKSUM_ADDR                (APP_END_ADDR - 4UL)

#define APP_SRAM_BASE                    (SRAM_BASE_ADDR)
#define APP_SRAM_SIZE                    (SRAM_SIZE_BYTES)

#endif /* __MEMORY_MAP_H__ */
