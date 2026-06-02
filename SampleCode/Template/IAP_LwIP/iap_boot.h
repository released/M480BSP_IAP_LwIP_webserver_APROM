/**
 ******************************************************************************
 * @file     iap_boot.h
 * @brief    IAP bootloader definitions - memory layout and HTTP credentials
 *
 * =================================================================
 * Memory Layout (APROM Split: 128KB Boot + 384KB APP)
 * =================================================================
 *
 * APROM Total: 512KB (0x00000 - 0x7FFFF)
 *   Boot region:  128KB (0x00000 - 0x1FFFF)
 *   APP region:   384KB (0x20000 - 0x7FFFF)
 *   Checksum:      4 bytes at 0x7FFFC (APP_END_ADDR - 4)
 *
 * SRAM: device IRAM range used by APP image validation
 *   Current Keil project targets IRAM(0x20000000, 0x28000).
 *   Application stack must be within this range
 *   Bootloader validates the APP initial SP against this full range.
 *
 * =================================================================
 * Modifying Memory Layout
 * =================================================================
 * To change boot/app size, use SampleCode/Template/memory_map.h as the
 * single source of truth, then update the corresponding project settings:
 *
 * 1. SampleCode/Template/memory_map.h:
 *    - BOOT_SIZE_BYTES
 *    - APP_START_ADDR / APP_SIZE_BYTES / APP_CHECKSUM_ADDR
 *
 * 2. IAP_LwIP/Keil/IAP_ExeInSRAM.sct:
 *    - LR_BOOT size
 *
 * 3. AP Keil target memory:
 *    - RO-base
 *    - RO-size
 *
 * 4. AP/Keil/checksum_config.cmd:
 *    - APP_START, APP_SIZE, CRC_ADDR to match new layout
 *
 * Example 96KB boot split:
 *   BOOT_SIZE_BYTES = 0x00018000
 *   APP_START_ADDR = 0x00018000
 *   APP_SIZE_BYTES = 0x00068000
 *   APP_CHECKSUM_ADDR = 0x0007FFFC
 *
 * Example 128KB boot split:
 *   BOOT_END_ADDR = 0x00020000
 *   APP_START_ADDR = 0x00020000
 *   APP_SIZE_BYTES = 0x60000 (384KB)
 *   APP_CHECKSUM_ADDR = 0x0007FFFC
 *
 * =================================================================
 * Flash Page Size
 * =================================================================
 * M480 FMC page erase size: 4KB (0x1000)
 * Flash operations must be 4KB-aligned for erase
 *
 * See main.c for detailed hardware pin configuration (RMII, UART0, LEDs).
 *
 * =================================================================
 * HTTP Server Configuration
 * =================================================================
 * Default credentials (change before production):
 *   Username: admin
 *   Password: admin123
 *
 * Port: 80 (standard HTTP)
 *
 * Network settings (defined in iap_http.c):
 *   IP:      192.168.0.2
 *   Mask:    255.255.255.0
 *   Gateway: 192.168.0.1
 *
 ******************************************************************************
 */
#ifndef __IAP_BOOT_H__
#define __IAP_BOOT_H__

#include <stdint.h>
#include "../memory_map.h"

/* Flash page size (4KB for M480) */
#ifndef FMC_FLASH_PAGE_SIZE
#define FMC_FLASH_PAGE_SIZE    (0x1000UL)
#endif

/* HTTP credentials (configurable) */
#ifndef IAP_HTTP_USER
#define IAP_HTTP_USER          "admin"
#endif

#ifndef IAP_HTTP_PASS
#define IAP_HTTP_PASS          "admin123"
#endif

#define IAP_HTTP_PORT          (80U)

/* HTTP state machine */
typedef enum
{
    IAP_HTTP_IDLE = 0,
    IAP_HTTP_LOGIN,
    IAP_HTTP_UPLOAD,
    IAP_HTTP_UPLOAD_DONE,
    IAP_HTTP_RESET_DONE
} IAP_HTTP_STATE_T;

/* Upload state */
typedef enum
{
    UPLOAD_STATE_IDLE = 0,
    UPLOAD_STATE_PARSING_HEADERS,
    UPLOAD_STATE_RECEIVING_DATA,
    UPLOAD_STATE_COMPLETE
} UPLOAD_STATE_T;

#endif /* __IAP_BOOT_H__ */
