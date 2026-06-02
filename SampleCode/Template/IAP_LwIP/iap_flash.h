#ifndef __IAP_FLASH_H__
#define __IAP_FLASH_H__

#include <stdint.h>

/* Expose only the flash APIs that remain valid for the current
 * Ethernet/lwIP boot flow. APP program/verify must use the SRAM writer path.
 */
void IAP_Flash_Init(void);
int32_t IAP_Flash_EraseAppRegion(void);
int32_t IAP_Flash_ReadMemory(uint32_t u32Addr, uint32_t *pu32Data, uint32_t u32Len);
int32_t IAP_Flash_SramWriteAndVerify(uint32_t u32Addr,
                                     const uint32_t *pu32WriteData,
                                     uint32_t *pu32ReadData,
                                     uint32_t u32Len,
                                     uint32_t *pu32FailAddr,
                                     uint32_t *pu32Expected,
                                     uint32_t *pu32Actual);
uint32_t IAP_Flash_ReadMemoryWord(uint32_t u32Addr);
uint32_t IAP_Flash_GetWriteAddr(void);
void IAP_Flash_SetWriteAddr(uint32_t u32Addr);

#endif /* __IAP_FLASH_H__ */
