/**
 ******************************************************************************
 * @file     iap_crc.c
 * @brief    IAP CRC32 validation and APP validity check
 ******************************************************************************
 */
#include <stdio.h>
#include "NuMicro.h"
#include "iap_boot.h"
#include "iap_flash.h"

static void IAP_LogInvalidField(const char *pcFieldName, uint32_t u32Value)
{
    printf("[boot] APP invalid: %s = 0x%08lX\r\n",
           pcFieldName,
           (unsigned long)u32Value);
}

static void IAP_LogInvalidCrc(uint32_t u32CalcCrc, uint32_t u32StoredCrc)
{
    printf("[boot] APP invalid: calc CRC = 0x%08lX, stored CRC = 0x%08lX\r\n",
           (unsigned long)u32CalcCrc,
           (unsigned long)u32StoredCrc);
}

uint32_t IAP_Crc32(uint32_t u32Start, uint32_t u32Size)
{
    uint32_t u32Addr;
    uint32_t u32Crc = 0xFFFFFFFFUL;
    uint8_t i;
    uint8_t b;

    for (u32Addr = u32Start; u32Addr < (u32Start + u32Size); u32Addr += 4UL)
    {
        uint32_t u32Data = IAP_Flash_ReadMemoryWord(u32Addr);

        for (i = 0U; i < 4U; i++)
        {
            uint8_t u8Byte = (uint8_t)(u32Data >> (i * 8U));
            u32Crc ^= u8Byte;
            for (b = 0U; b < 8U; b++)
            {
                if (u32Crc & 1UL)
                {
                    u32Crc = (u32Crc >> 1U) ^ 0xEDB88320UL;
                }
                else
                {
                    u32Crc >>= 1U;
                }
            }
        }
    }

    return ~u32Crc;
}

int32_t IAP_IsValidApp(void)
{
    uint32_t u32Sp = 0U;
    uint32_t u32Rv = 0U;
    uint32_t u32StoredCrc = 0U;
    uint32_t u32CalcCrc;

    u32Sp = IAP_Flash_ReadMemoryWord(APP_START_ADDR);
    u32Rv = IAP_Flash_ReadMemoryWord(APP_START_ADDR + 4UL);
    u32StoredCrc = IAP_Flash_ReadMemoryWord(APP_CHECKSUM_ADDR);


    if ((u32Sp < APP_SRAM_BASE) || (u32Sp >= (APP_SRAM_BASE + APP_SRAM_SIZE)))
    {
        IAP_LogInvalidField("SP", u32Sp);
        return 0;
    }

    if ((u32Rv < APP_START_ADDR) || (u32Rv >= APP_END_ADDR) || ((u32Rv & 1UL) == 0UL))
    {
        IAP_LogInvalidField("reset vector", u32Rv);
        return 0;
    }

    if ((u32StoredCrc == 0xFFFFFFFFUL) || (u32StoredCrc == 0x00000000UL))
    {
        IAP_LogInvalidField("stored CRC", u32StoredCrc);
        return 0;
    }

    u32CalcCrc = IAP_Crc32(APP_START_ADDR, APP_SIZE_BYTES - 4UL);
    if (u32CalcCrc != u32StoredCrc)
    {
        IAP_LogInvalidCrc(u32CalcCrc, u32StoredCrc);
        return 0;
    }

    return 1;
}

void IAP_JumpToApp(void)
{
    __set_PRIMASK(1);
    FMC_SetVectorPageAddr(APP_START_ADDR);
    SYS_ResetCPU();
    while (1)
    {
    }
}
