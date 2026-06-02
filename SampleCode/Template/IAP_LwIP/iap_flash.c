/**
 ******************************************************************************
 * @file     iap_flash.c
 * @brief    IAP flash operations - erase, write, read, verify
 *
 * Note:
 * For M487 lwIP web IAP, APROM flash update is not reliable when EMAC/lwIP
 * runtime is active and the flash writer still executes from APROM.
 * The SRAM writer path below is used to keep the flash critical section,
 * vector fetch, and helper code out of APROM during erase/program/verify.
 *
 * Keep this SRAM path for Ethernet/lwIP based firmware update.
 * If it is removed later, EMAC related runtime activity may cause APP flash
 * upgrade to fail even though the same FMC flow works in non-Ethernet IAP.
 ******************************************************************************
 */
#include "NuMicro.h"
#include "iap_boot.h"
#include "iap_flash.h"

static uint32_t s_u32FlashWriteAddress = 0;
#define FMC_BLOCK_SIZE           (FMC_FLASH_PAGE_SIZE * 4UL)
#define IAP_FLASH_VERIFY_RETRY_COUNT    (3U)

#if defined(__CC_ARM) || defined(__ARMCC_VERSION)
#define IAP_SRAM_CODE_ATTR       __attribute__((section("SRAMCode"), noinline))
#else
#define IAP_SRAM_CODE_ATTR
#endif

uint32_t IAP_Flash_ReadMemoryWord(uint32_t u32Addr);

/* SRAM flash writer helpers.
 * These functions must stay in SRAM so flash update does not execute from
 * APROM while Ethernet stack activity is present.
 *
 * Reference note:
 * M031 XMODEM/HID examples and the Torpedo ISP sample use standard
 * FMC_ISPCMD_READ / PROGRAM / PAGE_ERASE helpers directly from APROM and do
 * not add an extra interrupt shutdown wrapper around READ.
 *
 * This M487 lwIP bootloader intentionally differs:
 * the flash critical path still runs from SRAM and still stops EMAC runtime
 * activity before FMC access, but read-back is now aligned back to
 * FMC_ISPCMD_READ so boot CRC/verify behavior matches the non-Ethernet IAP
 * references more closely.
 */
static void IAP_Sram_UnlockReg(void) IAP_SRAM_CODE_ATTR;
static void IAP_Sram_FmcOpen(void) IAP_SRAM_CODE_ATTR;
static void IAP_Sram_FmcEnableApUpdate(void) IAP_SRAM_CODE_ATTR;
static uint32_t IAP_Sram_IsIrqEnabled(IRQn_Type eIrq) IAP_SRAM_CODE_ATTR;
static void IAP_Sram_DisableIrq(IRQn_Type eIrq) IAP_SRAM_CODE_ATTR;
static void IAP_Sram_EnableIrq(IRQn_Type eIrq) IAP_SRAM_CODE_ATTR;
static void IAP_Sram_EnterCritical(uint32_t *pu32Primask,
                                   uint32_t *pu32EmacTxEnabled,
                                   uint32_t *pu32EmacRxEnabled,
                                   uint32_t *pu32Tmr1Enabled,
                                   uint32_t *pu32Uart0Enabled,
                                   uint32_t *pu32EmacCtl) IAP_SRAM_CODE_ATTR;
static void IAP_Sram_ExitCritical(uint32_t u32Primask,
                                  uint32_t u32EmacTxEnabled,
                                  uint32_t u32EmacRxEnabled,
                                  uint32_t u32Tmr1Enabled,
                                  uint32_t u32Uart0Enabled,
                                  uint32_t u32EmacCtl) IAP_SRAM_CODE_ATTR;
static int32_t IAP_Sram_FlashProc(uint32_t u32Cmd,
                                  uint32_t u32AddrStart,
                                  uint32_t u32AddrEnd,
                                  uint32_t *pu32Data) IAP_SRAM_CODE_ATTR;
static int32_t IAP_Sram_PageErase(uint32_t u32Addr) IAP_SRAM_CODE_ATTR;
static int32_t IAP_Sram_WriteWords(uint32_t u32Addr,
                                   const uint32_t *pu32Data,
                                   uint32_t u32Len) IAP_SRAM_CODE_ATTR;
static int32_t IAP_Sram_ReadMemoryWords(uint32_t u32Addr,
                                        uint32_t *pu32Data,
                                        uint32_t u32Len) IAP_SRAM_CODE_ATTR;
static int32_t IAP_Sram_ReadMappedWords(uint32_t u32Addr,
                                        uint32_t *pu32Data,
                                        uint32_t u32Len) IAP_SRAM_CODE_ATTR;

static void IAP_Sram_UnlockReg(void)
{
    SYS->REGLCTL = 0x59UL;
    SYS->REGLCTL = 0x16UL;
    SYS->REGLCTL = 0x88UL;
}

static void IAP_Sram_FmcOpen(void)
{
    FMC->ISPCTL |= FMC_ISPCTL_ISPEN_Msk;
}

static void IAP_Sram_FmcEnableApUpdate(void)
{
    FMC->ISPCTL |= FMC_ISPCTL_APUEN_Msk;
    FMC->ISPCTL |= FMC_ISPCTL_ISPFF_Msk;
}

static uint32_t IAP_Sram_IsIrqEnabled(IRQn_Type eIrq)
{
    uint32_t u32Index;
    uint32_t u32Mask;

    if ((int32_t)eIrq < 0)
    {
        return 0UL;
    }

    u32Index = ((uint32_t)eIrq >> 5U);
    u32Mask = (1UL << ((uint32_t)eIrq & 0x1FUL));
    return ((NVIC->ISER[u32Index] & u32Mask) != 0UL) ? 1UL : 0UL;
}

static void IAP_Sram_DisableIrq(IRQn_Type eIrq)
{
    uint32_t u32Index;
    uint32_t u32Mask;

    if ((int32_t)eIrq < 0)
    {
        return;
    }

    u32Index = ((uint32_t)eIrq >> 5U);
    u32Mask = (1UL << ((uint32_t)eIrq & 0x1FUL));
    NVIC->ICER[u32Index] = u32Mask;
}

static void IAP_Sram_EnableIrq(IRQn_Type eIrq)
{
    uint32_t u32Index;
    uint32_t u32Mask;

    if ((int32_t)eIrq < 0)
    {
        return;
    }

    u32Index = ((uint32_t)eIrq >> 5U);
    u32Mask = (1UL << ((uint32_t)eIrq & 0x1FUL));
    NVIC->ISER[u32Index] = u32Mask;
}

static void IAP_Sram_EnterCritical(uint32_t *pu32Primask,
                                   uint32_t *pu32EmacTxEnabled,
                                   uint32_t *pu32EmacRxEnabled,
                                   uint32_t *pu32Tmr1Enabled,
                                   uint32_t *pu32Uart0Enabled,
                                   uint32_t *pu32EmacCtl)
{
    *pu32Primask = __get_PRIMASK();
    *pu32EmacTxEnabled = IAP_Sram_IsIrqEnabled(EMAC_TX_IRQn);
    *pu32EmacRxEnabled = IAP_Sram_IsIrqEnabled(EMAC_RX_IRQn);
    *pu32Tmr1Enabled = IAP_Sram_IsIrqEnabled(TMR1_IRQn);
    *pu32Uart0Enabled = IAP_Sram_IsIrqEnabled(UART0_IRQn);
    *pu32EmacCtl = EMAC->CTL;

    IAP_Sram_DisableIrq(EMAC_TX_IRQn);
    IAP_Sram_DisableIrq(EMAC_RX_IRQn);
    IAP_Sram_DisableIrq(TMR1_IRQn);
    IAP_Sram_DisableIrq(UART0_IRQn);
    EMAC->CTL &= ~(EMAC_CTL_RXON_Msk | EMAC_CTL_TXON_Msk);
    __DSB();
    __ISB();
    __set_PRIMASK(1U);
}

static void IAP_Sram_ExitCritical(uint32_t u32Primask,
                                  uint32_t u32EmacTxEnabled,
                                  uint32_t u32EmacRxEnabled,
                                  uint32_t u32Tmr1Enabled,
                                  uint32_t u32Uart0Enabled,
                                  uint32_t u32EmacCtl)
{
    EMAC->CTL = u32EmacCtl;
    __set_PRIMASK(u32Primask);

    if (u32EmacTxEnabled != 0UL)
    {
        IAP_Sram_EnableIrq(EMAC_TX_IRQn);
    }

    if (u32EmacRxEnabled != 0UL)
    {
        IAP_Sram_EnableIrq(EMAC_RX_IRQn);
    }

    if (u32Tmr1Enabled != 0UL)
    {
        IAP_Sram_EnableIrq(TMR1_IRQn);
    }

    if (u32Uart0Enabled != 0UL)
    {
        IAP_Sram_EnableIrq(UART0_IRQn);
    }
}

static int32_t IAP_Sram_FlashProc(uint32_t u32Cmd,
                                  uint32_t u32AddrStart,
                                  uint32_t u32AddrEnd,
                                  uint32_t *pu32Data)
{
    uint32_t u32Addr;
    uint32_t u32Reg;
    uint32_t u32Primask;
    uint32_t u32EmacTxEnabled;
    uint32_t u32EmacRxEnabled;
    uint32_t u32Tmr1Enabled;
    uint32_t u32Uart0Enabled;
    uint32_t u32EmacCtl;

    IAP_Sram_EnterCritical(&u32Primask,
                           &u32EmacTxEnabled,
                           &u32EmacRxEnabled,
                           &u32Tmr1Enabled,
                           &u32Uart0Enabled,
                           &u32EmacCtl);

    for (u32Addr = u32AddrStart; u32Addr < u32AddrEnd; pu32Data++)
    {
        FMC->ISPCMD = u32Cmd;
        FMC->ISPADDR = u32Addr;

        if ((u32Cmd == FMC_ISPCMD_PROGRAM) && (pu32Data != NULL))
        {
            FMC->ISPDAT = *pu32Data;
        }

        FMC->ISPTRG = FMC_ISPTRG_ISPGO_Msk;
        __ISB();

        while ((FMC->ISPTRG & FMC_ISPTRG_ISPGO_Msk) != 0UL)
        {
        }

        u32Reg = FMC->ISPCTL;
        if ((u32Reg & FMC_ISPCTL_ISPFF_Msk) != 0UL)
        {
            FMC->ISPCTL = u32Reg;
            IAP_Sram_ExitCritical(u32Primask,
                                  u32EmacTxEnabled,
                                  u32EmacRxEnabled,
                                  u32Tmr1Enabled,
                                  u32Uart0Enabled,
                                  u32EmacCtl);
            return -1;
        }

        if ((u32Cmd == FMC_ISPCMD_READ) && (pu32Data != NULL))
        {
            *pu32Data = FMC->ISPDAT;
        }

        if (u32Cmd == FMC_ISPCMD_PAGE_ERASE)
        {
            u32Addr += FMC_FLASH_PAGE_SIZE;
        }
        else
        {
            u32Addr += 4UL;
        }
    }

    IAP_Sram_ExitCritical(u32Primask,
                          u32EmacTxEnabled,
                          u32EmacRxEnabled,
                          u32Tmr1Enabled,
                          u32Uart0Enabled,
                          u32EmacCtl);
    return 0;
}

static int32_t IAP_Sram_PageErase(uint32_t u32Addr)
{
    return IAP_Sram_FlashProc(FMC_ISPCMD_PAGE_ERASE, u32Addr, u32Addr + 4UL, NULL);
}

static int32_t IAP_Sram_WriteWords(uint32_t u32Addr,
                                   const uint32_t *pu32Data,
                                   uint32_t u32Len)
{
    return IAP_Sram_FlashProc(FMC_ISPCMD_PROGRAM,
                              u32Addr,
                              u32Addr + (u32Len * 4UL),
                              (uint32_t *)pu32Data);
}

static int32_t IAP_Sram_ReadMemoryWords(uint32_t u32Addr,
                                        uint32_t *pu32Data,
                                        uint32_t u32Len)
{
    return IAP_Sram_FlashProc(FMC_ISPCMD_READ,
                              u32Addr,
                              u32Addr + (u32Len * 4UL),
                              pu32Data);
}

static int32_t IAP_Sram_ReadMappedWords(uint32_t u32Addr,
                                        uint32_t *pu32Data,
                                        uint32_t u32Len)
{
    uint32_t i;

    if ((u32Addr < APP_START_ADDR) || ((u32Addr + (u32Len * 4UL)) > APP_END_ADDR))
    {
        return -1;
    }

    if (pu32Data == NULL)
    {
        return -1;
    }

    for (i = 0U; i < u32Len; i++)
    {
        pu32Data[i] = *(volatile uint32_t *)(u32Addr + (i * 4UL));
    }

    return 0;
}

static uint32_t IAP_Flash_IsIrqEnabled(IRQn_Type eIrq)
{
    uint32_t u32Index;
    uint32_t u32Mask;

    if ((int32_t)eIrq < 0)
    {
        return 0UL;
    }

    u32Index = ((uint32_t)eIrq >> 5U);
    u32Mask = (1UL << ((uint32_t)eIrq & 0x1FUL));
    return ((NVIC->ISER[u32Index] & u32Mask) != 0UL) ? 1UL : 0UL;
}

static void IAP_Flash_EnterCritical(uint32_t *pu32Primask,
                                    uint32_t *pu32EmacTxEnabled,
                                    uint32_t *pu32EmacRxEnabled,
                                    uint32_t *pu32Tmr1Enabled,
                                    uint32_t *pu32Uart0Enabled,
                                    uint32_t *pu32EmacCtl)
{
    *pu32Primask = __get_PRIMASK();

    *pu32EmacTxEnabled = IAP_Flash_IsIrqEnabled(EMAC_TX_IRQn);
    *pu32EmacRxEnabled = IAP_Flash_IsIrqEnabled(EMAC_RX_IRQn);
    *pu32Tmr1Enabled = IAP_Flash_IsIrqEnabled(TMR1_IRQn);
    *pu32Uart0Enabled = IAP_Flash_IsIrqEnabled(UART0_IRQn);
    *pu32EmacCtl = EMAC->CTL;

    NVIC_DisableIRQ(EMAC_TX_IRQn);
    NVIC_DisableIRQ(EMAC_RX_IRQn);
    NVIC_DisableIRQ(TMR1_IRQn);
    NVIC_DisableIRQ(UART0_IRQn);
    EMAC->CTL &= ~(EMAC_CTL_RXON_Msk | EMAC_CTL_TXON_Msk);
    __DSB();
    __ISB();
    __set_PRIMASK(1U);
}

static void IAP_Flash_ExitCritical(uint32_t u32Primask,
                                   uint32_t u32EmacTxEnabled,
                                   uint32_t u32EmacRxEnabled,
                                   uint32_t u32Tmr1Enabled,
                                   uint32_t u32Uart0Enabled,
                                   uint32_t u32EmacCtl)
{
    EMAC->CTL = u32EmacCtl;
    __set_PRIMASK(u32Primask);

    if (u32EmacTxEnabled != 0UL)
    {
        NVIC_EnableIRQ(EMAC_TX_IRQn);
    }

    if (u32EmacRxEnabled != 0UL)
    {
        NVIC_EnableIRQ(EMAC_RX_IRQn);
    }

    if (u32Tmr1Enabled != 0UL)
    {
        NVIC_EnableIRQ(TMR1_IRQn);
    }

    if (u32Uart0Enabled != 0UL)
    {
        NVIC_EnableIRQ(UART0_IRQn);
    }
}

void IAP_Flash_Init(void)
{
    SYS_UnlockReg();
    FMC_Open();
    FMC_ENABLE_AP_UPDATE();
    FMC->ISPCTL |= FMC_ISPCTL_ISPFF_Msk;
}

int32_t IAP_Flash_EraseAppRegion(void)
{
    uint32_t u32Addr;
    uint32_t u32Cmd;
    uint32_t u32Size;
    uint32_t u32Remain;
    uint32_t u32Reg;
    uint32_t u32Primask;
    uint32_t u32EmacTxEnabled;
    uint32_t u32EmacRxEnabled;
    uint32_t u32Tmr1Enabled;
    uint32_t u32Uart0Enabled;
    uint32_t u32EmacCtl;

    u32Addr = APP_START_ADDR;
    u32Remain = APP_SIZE_BYTES;
    IAP_Flash_EnterCritical(&u32Primask,
                            &u32EmacTxEnabled,
                            &u32EmacRxEnabled,
                            &u32Tmr1Enabled,
                            &u32Uart0Enabled,
                            &u32EmacCtl);

    while (u32Remain > 0UL)
    {
        if ((u32Remain >= FMC_BANK_SIZE) && ((u32Addr & (FMC_BANK_SIZE - 1UL)) == 0UL))
        {
            u32Cmd = FMC_ISPCMD_BANK_ERASE;
            u32Size = FMC_BANK_SIZE;
        }
        else if ((u32Remain >= FMC_BLOCK_SIZE) && ((u32Addr & (FMC_BLOCK_SIZE - 1UL)) == 0UL))
        {
            u32Cmd = FMC_ISPCMD_BLOCK_ERASE;
            u32Size = FMC_BLOCK_SIZE;
        }
        else
        {
            u32Cmd = FMC_ISPCMD_PAGE_ERASE;
            u32Size = FMC_FLASH_PAGE_SIZE;
        }

        FMC->ISPCMD = u32Cmd;
        FMC->ISPADDR = u32Addr;
        FMC->ISPTRG = FMC_ISPTRG_ISPGO_Msk;
        __ISB();

        while (FMC->ISPTRG & FMC_ISPTRG_ISPGO_Msk)
        {
        }

        u32Reg = FMC->ISPCTL;
        if (u32Reg & FMC_ISPCTL_ISPFF_Msk)
        {
            FMC->ISPCTL = u32Reg;
            IAP_Flash_ExitCritical(u32Primask,
                                   u32EmacTxEnabled,
                                   u32EmacRxEnabled,
                                   u32Tmr1Enabled,
                                   u32Uart0Enabled,
                                   u32EmacCtl);
            printf("[boot] flash erase failed at 0x%08X, cmd=0x%08X\r\n",
                   (unsigned int)u32Addr,
                   (unsigned int)u32Cmd);
            return -1;
        }

        u32Addr += u32Size;
        u32Remain -= u32Size;
    }

    IAP_Flash_ExitCritical(u32Primask,
                           u32EmacTxEnabled,
                           u32EmacRxEnabled,
                           u32Tmr1Enabled,
                           u32Uart0Enabled,
                           u32EmacCtl);
    return 0;
}


int32_t IAP_Flash_ReadMemory(uint32_t u32Addr, uint32_t *pu32Data, uint32_t u32Len)
{
    if ((u32Addr < APP_START_ADDR) || (u32Addr >= APP_END_ADDR))
    {
        return -1;
    }

    if ((u32Addr + (u32Len * 4UL)) > APP_END_ADDR)
    {
        return -1;
    }

    IAP_Sram_UnlockReg();
    IAP_Sram_FmcOpen();
    IAP_Sram_FmcEnableApUpdate();

    return IAP_Sram_ReadMemoryWords(u32Addr, pu32Data, u32Len);
}

int32_t IAP_Flash_SramWriteAndVerify(uint32_t u32Addr,
                                     const uint32_t *pu32WriteData,
                                     uint32_t *pu32ReadData,
                                     uint32_t u32Len,
                                     uint32_t *pu32FailAddr,
                                     uint32_t *pu32Expected,
                                     uint32_t *pu32Actual)
{
    uint32_t i;
    uint32_t u32RetryAddr;
    uint32_t u32RetryRead;
    uint32_t u32FirstRead;
    uint32_t u32RetryAttempt;
    uint32_t u32Recovered;
    uint32_t u32MappedRead;
    const char *pcMismatchSource;

    if ((u32Addr < APP_START_ADDR) || ((u32Addr + (u32Len * 4UL)) > APP_END_ADDR))
    {
        return -1;
    }

    if ((pu32WriteData == NULL) || (pu32ReadData == NULL))
    {
        return -1;
    }

    IAP_Sram_UnlockReg();
    IAP_Sram_FmcOpen();
    IAP_Sram_FmcEnableApUpdate();

    if (IAP_Sram_WriteWords(u32Addr, pu32WriteData, u32Len) != 0)
    {
        return -2;
    }

    if (IAP_Sram_ReadMemoryWords(u32Addr, pu32ReadData, u32Len) != 0)
    {
        return -3;
    }

    for (i = 0U; i < u32Len; i++)
    {
        u32MappedRead = 0xFFFFFFFFUL;
        if (IAP_Sram_ReadMappedWords(u32Addr + (i * 4UL), &u32MappedRead, 1U) != 0)
        {
            if (pu32FailAddr != NULL)
            {
                *pu32FailAddr = u32Addr + (i * 4UL);
            }

            if (pu32Expected != NULL)
            {
                *pu32Expected = pu32WriteData[i];
            }

            if (pu32Actual != NULL)
            {
                *pu32Actual = pu32ReadData[i];
            }

            printf("[boot] flash direct readback failed at 0x%08lX, wrote=0x%08lX, fmc read=0x%08lX\r\n",
                   (unsigned long)(u32Addr + (i * 4UL)),
                   (unsigned long)pu32WriteData[i],
                   (unsigned long)pu32ReadData[i]);
            return -3;
        }

        if ((pu32ReadData[i] != pu32WriteData[i]) || (u32MappedRead != pu32WriteData[i]))
        {
            u32RetryAddr = u32Addr + (i * 4UL);
            u32RetryRead = pu32ReadData[i];
            u32FirstRead = pu32ReadData[i];
            u32Recovered = 0U;
            if ((u32RetryRead != pu32WriteData[i]) && (u32MappedRead == pu32WriteData[i]))
            {
                pcMismatchSource = "FMC read";
            }
            else if ((u32RetryRead == pu32WriteData[i]) && (u32MappedRead != pu32WriteData[i]))
            {
                pcMismatchSource = "direct read";
            }
            else
            {
                pcMismatchSource = "FMC read + direct read";
            }

            printf("[boot] flash compare mismatch at 0x%08lX, wrote=0x%08lX, fmc read=0x%08lX, direct read=0x%08lX, source=%s\r\n",
                   (unsigned long)u32RetryAddr,
                   (unsigned long)pu32WriteData[i],
                   (unsigned long)u32RetryRead,
                   (unsigned long)u32MappedRead,
                   pcMismatchSource);

            if ((u32RetryRead != pu32WriteData[i]) && (u32MappedRead == pu32WriteData[i]))
            {
                pu32ReadData[i] = u32MappedRead;
                continue;
            }

            for (u32RetryAttempt = 0U; u32RetryAttempt < IAP_FLASH_VERIFY_RETRY_COUNT; u32RetryAttempt++)
            {
                if (IAP_Sram_WriteWords(u32RetryAddr, &pu32WriteData[i], 1U) != 0)
                {
                    if (pu32FailAddr != NULL)
                    {
                        *pu32FailAddr = u32RetryAddr;
                    }

                    if (pu32Expected != NULL)
                    {
                        *pu32Expected = pu32WriteData[i];
                    }

                    if (pu32Actual != NULL)
                    {
                        *pu32Actual = u32RetryRead;
                    }

                    return -4;
                }

                if (IAP_Sram_ReadMemoryWords(u32RetryAddr, &u32RetryRead, 1U) != 0)
                {
                    if (pu32FailAddr != NULL)
                    {
                        *pu32FailAddr = u32RetryAddr;
                    }

                    if (pu32Expected != NULL)
                    {
                        *pu32Expected = pu32WriteData[i];
                    }

                    if (pu32Actual != NULL)
                    {
                        *pu32Actual = pu32ReadData[i];
                    }

                    return -3;
                }

                u32MappedRead = 0xFFFFFFFFUL;
                if (IAP_Sram_ReadMappedWords(u32RetryAddr, &u32MappedRead, 1U) != 0)
                {
                    if (pu32FailAddr != NULL)
                    {
                        *pu32FailAddr = u32RetryAddr;
                    }

                    if (pu32Expected != NULL)
                    {
                        *pu32Expected = pu32WriteData[i];
                    }

                    if (pu32Actual != NULL)
                    {
                        *pu32Actual = u32RetryRead;
                    }

                    printf("[boot] flash direct readback failed after retry at 0x%08lX, wrote=0x%08lX, fmc read=0x%08lX\r\n",
                           (unsigned long)u32RetryAddr,
                           (unsigned long)pu32WriteData[i],
                           (unsigned long)u32RetryRead);
                    return -3;
                }

                pu32ReadData[i] = u32RetryRead;
                if ((u32RetryRead == pu32WriteData[i]) && (u32MappedRead == pu32WriteData[i]))
                {
                    u32Recovered = 1U;
                    break;
                }
            }

            if (u32Recovered == 0U)
            {
                if (u32MappedRead == pu32WriteData[i])
                {
                    pu32ReadData[i] = u32MappedRead;
                    printf("[boot] flash word direct-read verify recovered at 0x%08lX, wrote=0x%08lX, fmc read=0x%08lX\r\n",
                           (unsigned long)u32RetryAddr,
                           (unsigned long)pu32WriteData[i],
                           (unsigned long)u32RetryRead);
                    continue;
                }

                if (pu32FailAddr != NULL)
                {
                    *pu32FailAddr = u32RetryAddr;
                }

                if (pu32Expected != NULL)
                {
                    *pu32Expected = pu32WriteData[i];
                }

                if (pu32Actual != NULL)
                {
                    *pu32Actual = u32RetryRead;
                }

                return -4;
            }

            printf("[boot] flash word retry recovered at 0x%08lX, wrote=0x%08lX, first read=0x%08lX, attempts=%lu\r\n",
                   (unsigned long)u32RetryAddr,
                   (unsigned long)pu32WriteData[i],
                   (unsigned long)u32FirstRead,
                   (unsigned long)(u32RetryAttempt + 1UL));
        }
    }

    return 0;
}

uint32_t IAP_Flash_ReadMemoryWord(uint32_t u32Addr)
{
    uint32_t u32Data;

    if ((u32Addr < APP_START_ADDR) || (u32Addr >= APP_END_ADDR))
    {
        return 0xFFFFFFFFUL;
    }

    u32Data = 0xFFFFFFFFUL;
    if (IAP_Flash_ReadMemory(u32Addr, &u32Data, 1U) != 0)
    {
        return 0xFFFFFFFFUL;
    }

    return u32Data;
}
uint32_t IAP_Flash_GetWriteAddr(void)
{
    return s_u32FlashWriteAddress;
}

void IAP_Flash_SetWriteAddr(uint32_t u32Addr)
{
    s_u32FlashWriteAddress = u32Addr;
}
