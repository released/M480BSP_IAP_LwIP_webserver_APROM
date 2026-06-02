#ifndef __IAP_CRC_H__
#define __IAP_CRC_H__

#include <stdint.h>

uint32_t IAP_Crc32(uint32_t u32Start, uint32_t u32Size);
int32_t IAP_IsValidApp(void);
void IAP_JumpToApp(void);

#endif /* __IAP_CRC_H__ */
