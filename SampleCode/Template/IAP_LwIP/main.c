/**
 ******************************************************************************
 * @file     main.c
 * @brief    IAP bootloader with HTTP firmware update
 *
 * =================================================================
 * M487 M480 IAP Bootloader - HTTP Firmware Update
 * =================================================================
 *
 * This bootloader runs in the APROM boot region (128KB) and provides
 * HTTP-based firmware update functionality via Ethernet.
 *
 * =================================================================
 * Quick Start - Flashing Firmware via Web Browser
 * =================================================================
 * 1. Connect MCU Ethernet to PC (direct cable or through switch)
 * 2. Set PC static IP: 192.168.0.x (where x != 2, e.g., 192.168.0.10)
 * 3. Open browser and navigate to: http://192.168.0.2:80
 * 4. Login with default credentials: admin / admin123
 * 5. Upload new firmware .bin file
 * 6. Click "resetmcu.cgi" link to reboot and run new firmware
 *
 * Default network settings (defined in iap_http.c):
 *   IP:      192.168.0.2
 *   Mask:    255.255.255.0
 *   Gateway: 192.168.0.1
 *   Port:    80
 *
 * =================================================================
 * Memory Layout
 * =================================================================
 * BOOT region: 0x00000 - 0x1FFFF (128 KB)
 * APP region:  0x20000 - 0x7FFFF (384 KB)
 * Checksum:    0x7FFFC (last 4 bytes of APP region)
 *
 * See iap_boot.h for detailed memory layout configuration.
 *
 * =================================================================
 * Hardware Configuration (Boot Code)
 * =================================================================
 * RMII Ethernet Pins (fixed, cannot remap):
 *   PA6  - EMAC_RMII_RXERR    ( Receive error)
 *   PA7  - EMAC_RMII_CRSDV   ( Carrier sense / Receive data valid)
 *   PC6  - EMAC_RMII_RXD1    ( RMII receive data bit 1)
 *   PC7  - EMAC_RMII_RXD0    ( RMII receive data bit 0)
 *   PC8  - EMAC_RMII_REFCLK  ( Reference clock from PHY)
 *   PE8  - EMAC_RMII_MDC     ( Management data clock)
 *   PE9  - EMAC_RMII_MDIO    ( Management data I/O)
 *   PE10 - EMAC_RMII_TXD0    ( RMII transmit data bit 0)
 *   PE11 - EMAC_RMII_TXD1    ( RMII transmit data bit 1)
 *   PE12 - EMAC_RMII_TXEN    ( Transmit enable)
 *
 * UART0 Debug Port (115200-8n1):
 *   PB12 - UART0_RXD
 *   PB13 - UART0_TXD
 *
 * Boot force-stay input:
 *   PF11 - SW3, low-active, stay in bootloader
 *
 * Debug LEDs (optional):
 *   PH0  - GPIO output (LED0)
 *   PH1  - GPIO output (LED1)
 *   PH2  - GPIO output (LED2)
 *
 * Note: PB12/PB13 are used for UART0 debug, not Ethernet.
 *       Ethernet RMII pins are dedicated and cannot be remapped.
 *
 * =================================================================
 * Flash Page Size
 * =================================================================
 * M480 FMC page erase size: 4KB (0x1000)
 * Flash operations must be 4KB-aligned for erase
 * =================================================================
 * Stack and Heap Sizing
 * =================================================================
 * This is a single-project environment with lwIP TCP/IP stack.
 * The linker script configures stack/heap in the SRAM region.
 *
 * Recommended sizing for IAP_LWIP (bootloader):
 *   Stack: 2KB - 4KB   (0x800 - 0x1000)
 *   Heap:  4KB - 8KB   (0x1000 - 0x2000)
 *          (lwIP needs memory pools, adjust based on TCP connections)
 *
 * Recommended sizing for AP (application):
 *   Stack: 4KB - 8KB   (0x1000 - 0x2000)
 *   Heap:  8KB - 16KB  (0x2000 - 0x4000)
 *          (lwIP + application buffers)
 *
 * lwIP memory requirements:
 *   - MEM_SIZE: ~4KB-8KB (0x1000 - 0x2000)
 *   - MEMP_NUM_PBUF: ~8
 *   - MEMP_NUM_TCP_PCB: ~5
 *   - PBUF_POOL_SIZE: ~8
 *
 * To configure in Keil linker script (.sct or .ld):
 *   Example for IAP_LWIP (4KB stack + 8KB heap):
 *     RW_IRAM1 +0x2000 0x2001F000  {  ; RW region: 8KB at 0x2001F000
 *       .heap +0 0x2000            ; 8KB heap
 *       .stack +0 0x1000          ; 4KB stack (placed at end)
 *     }
 *
 *   Example for AP (8KB stack + 16KB heap):
 *     RW_IRAM1 +0x4000 0x2001C000  {  ; RW region: 24KB at 0x2001C000
 *       .heap +0 0x4000            ; 16KB heap
 *       .stack +0 0x2000          ; 8KB stack
 *     }
 *
 * Monitor serial output for "out of memory" errors during development.
 * If malloc/tcp_write failures occur, increase heap in linker script.
 *
 * Current default (.ld files in Library/Device/Nuvoton/M480/Source/GCC/):
 *   SRAM: ORIGIN = 0x20000000, LENGTH = 0x20000 (128KB)
 *   Default: all SRAM used for .bss/.data/.heap/.stack
 *
 * To check actual usage:
 *   1. Build project and open .map file
 *   2. Search for section sizes: .heap, .stack
 *   3. Watch serial output for runtime malloc failures
 *
 * =================================================================
 * Validation
 * =================================================================
 * On boot, the bootloader validates APP via CRC32 checksum.
 * - If APP is valid: bootloader jumps to APP immediately
 * - If APP is invalid or update needed: HTTP server starts
 *
 * APP validation requires:
 *   1. Valid stack pointer at APP_START_ADDR (0x20000)
 *   2. Valid reset vector at APP_START_ADDR+4 (odd address for Thumb mode)
 *   3. CRC32 stored at APP_CHECKSUM_ADDR (0x7FFFC)
 *   4. CRC32 must match computed CRC of APP region
 *
 * The AP project must run generateChecksum.bat after building
 * to append the CRC32 checksum to the binary.
 *
 ******************************************************************************
 */
#include <stdio.h>
#include <string.h>
#include "NuMicro.h"

#include "iap_boot.h"
#include "iap_flash.h"
#include "iap_crc.h"
#include "iap_http.h"

/*_____ D E C L A R A T I O N S ____________________________________________*/
extern void *__Vectors;

/*_____ D E F I N I T I O N S ______________________________________________*/
#if defined(__CC_ARM) || defined(__ARMCC_VERSION)
#define IAP_VECTOR_SECTION_ATTR  __attribute__((section("VectorSection"), used))
#else
#define IAP_VECTOR_SECTION_ATTR
#endif

#define IAP_VECTOR_SRAM_SIZE     (0x200UL)

volatile unsigned long counter_systick = 0;
volatile uint32_t counter_tick = 0;
static uint8_t s_u8VectorsSram[IAP_VECTOR_SRAM_SIZE] IAP_VECTOR_SECTION_ATTR;
static uint8_t s_u8SramVectorRemapped = 0U;

/*_____ M A C R O S ________________________________________________________*/

/*_____ F U N C T I O N S __________________________________________________*/

unsigned long get_systick(void)
{
    return counter_systick;
}

void set_systick(unsigned long t)
{
    counter_systick = t;
}

void systick_counter(void)
{
    counter_systick++;
}

void SysTick_Handler(void)
{
    systick_counter();
}

void SysTick_enable(unsigned long ticks_per_second)
{
    set_systick(0);
    if (SysTick_Config(SystemCoreClock / ticks_per_second))
    {
        printf("Set system tick error!!\n");
        while (1);
    }
}

uint32_t get_tick(void)
{
    return counter_tick;
}

void set_tick(uint32_t t)
{
    counter_tick = t;
}

void tick_counter(void)
{
    counter_tick++;
}

void delay_ms(uint16_t ms)
{
    uint32_t start = get_tick();
    while ((uint32_t)(get_tick() - start) < (uint32_t)ms)
    {
    }
}

void TMR1_IRQHandler(void)
{
    if (TIMER_GetIntFlag(TIMER1) == 1)
    {
        TIMER_ClearIntFlag(TIMER1);
        tick_counter();
    }
}

void TIMER1_Init(void)
{
    TIMER_Open(TIMER1, TIMER_PERIODIC_MODE, 1000);
    TIMER_EnableInt(TIMER1);
    NVIC_EnableIRQ(TMR1_IRQn);
    TIMER_Start(TIMER1);
}

static uint8_t Boot_IsForceStayRequested(void)
{
    delay_ms(20U);
    return (PF11 == 0U) ? 1U : 0U;
}

/* Remap vectors to SRAM before starting the SRAM flash writer.
 * This avoids fetching interrupt vectors from APROM during the flash critical
 * section after EMAC/lwIP has become active.
 */
static void Boot_PrepareSramVectorRemap(void)
{
    uint32_t u32Primask;

    if (s_u8SramVectorRemapped != 0U)
    {
        return;
    }

    u32Primask = __get_PRIMASK();
    __set_PRIMASK(1U);

    memcpy(s_u8VectorsSram, &__Vectors, IAP_VECTOR_SRAM_SIZE);

    SYS_UnlockReg();
    FMC_Open();
    FMC_SetVectorPageAddr((uint32_t)&s_u8VectorsSram[0]);
    FMC_Close();
    SYS_LockReg();

    __set_PRIMASK(u32Primask);
    s_u8SramVectorRemapped = 1U;
}

void loop(void)
{
    IAP_HTTP_Poll();

    if ((get_systick() % 1000) == 0)
    {
    }
}

void UART0_IRQHandler(void)
{
    if (UART_GET_INT_FLAG(UART0, UART_INTSTS_RDAINT_Msk | UART_INTSTS_RXTOINT_Msk))
    {
        while (UART_GET_RX_EMPTY(UART0) == 0)
        {
            uint8_t res = UART_READ(UART0);
            (void)res;
        }
    }

    if (UART0->FIFOSTS & (UART_FIFOSTS_BIF_Msk | UART_FIFOSTS_FEF_Msk | UART_FIFOSTS_PEF_Msk | UART_FIFOSTS_RXOVIF_Msk))
    {
        UART_ClearIntFlag(UART0, (UART_INTSTS_RLSINT_Msk | UART_INTSTS_BUFERRINT_Msk));
    }
}

void UART0_Init(void)
{
    SYS_ResetModule(UART0_RST);
    UART_Open(UART0, 115200);
    UART_SetTimeoutCnt(UART0, 20);
    UART0->FIFO &= ~UART_FIFO_RFITL_4BYTES;
    UART0->FIFO |= UART_FIFO_RFITL_8BYTES;
    UART_ENABLE_INT(UART0, UART_INTEN_RDAIEN_Msk | UART_INTEN_TOCNTEN_Msk | UART_INTEN_RXTOIEN_Msk);
    NVIC_EnableIRQ(UART0_IRQn);
}

void GPIO_Init(void)
{
    SYS_UnlockReg();
    SYS->GPF_MFPH = (SYS->GPF_MFPH & ~(SYS_GPF_MFPH_PF11MFP_Msk)) | SYS_GPF_MFPH_PF11MFP_GPIO;
    SYS_LockReg();

    SYS->GPH_MFPL = (SYS->GPH_MFPL & ~(SYS_GPH_MFPL_PH0MFP_Msk)) | (SYS_GPH_MFPL_PH0MFP_GPIO);
    SYS->GPH_MFPL = (SYS->GPH_MFPL & ~(SYS_GPH_MFPL_PH1MFP_Msk)) | (SYS_GPH_MFPL_PH1MFP_GPIO);
    SYS->GPH_MFPL = (SYS->GPH_MFPL & ~(SYS_GPH_MFPL_PH2MFP_Msk)) | (SYS_GPH_MFPL_PH2MFP_GPIO);

    GPIO_SetMode(PF, BIT11, GPIO_MODE_INPUT);
    GPIO_SetMode(PH, BIT0, GPIO_MODE_OUTPUT);
    GPIO_SetMode(PH, BIT1, GPIO_MODE_OUTPUT);
    GPIO_SetMode(PH, BIT2, GPIO_MODE_OUTPUT);
}

void SYS_Init(void)
{
    SYS_UnlockReg();

    PF->MODE &= ~(GPIO_MODE_MODE2_Msk | GPIO_MODE_MODE3_Msk);

    CLK_EnableXtalRC(CLK_PWRCTL_HIRCEN_Msk);
    CLK_WaitClockReady(CLK_STATUS_HIRCSTB_Msk);

    CLK_EnableXtalRC(CLK_PWRCTL_HXTEN_Msk);
    CLK_WaitClockReady(CLK_STATUS_HXTSTB_Msk);

    CLK_SetCoreClock(FREQ_192MHZ);
    CLK->PCLKDIV = (CLK_PCLKDIV_APB0DIV_DIV2 | CLK_PCLKDIV_APB1DIV_DIV2);

    CLK_EnableModuleClock(TMR1_MODULE);
    CLK_SetModuleClock(TMR1_MODULE, CLK_CLKSEL1_TMR1SEL_HIRC, 0);

    CLK_EnableModuleClock(UART0_MODULE);
    CLK_SetModuleClock(UART0_MODULE, CLK_CLKSEL1_UART0SEL_HIRC, CLK_CLKDIV0_UART0(1));

    SYS->GPF_MFPH &= ~(SYS_GPF_MFPH_PF11MFP_Msk);
    SYS->GPF_MFPH |= SYS_GPF_MFPH_PF11MFP_GPIO;

    SYS->GPB_MFPH &= ~(SYS_GPB_MFPH_PB12MFP_Msk | SYS_GPB_MFPH_PB13MFP_Msk);
    SYS->GPB_MFPH |= (SYS_GPB_MFPH_PB12MFP_UART0_RXD | SYS_GPB_MFPH_PB13MFP_UART0_TXD);

    SystemCoreClockUpdate();
    SYS_LockReg();
}

int main()
{
    uint8_t force_stay_in_boot;
    uint8_t app_valid;

    SYS_Init();
    GPIO_Init();
    UART0_Init();
    TIMER1_Init();

    SysTick_enable(1000);

    printf("\n");
    printf("[boot] M480 IAP Bootloader (HTTP)\n");
    printf("[boot] Build date: %s %s\n", __DATE__, __TIME__);
    printf("[boot] Boot region: 0x%08X - 0x%08X\n", (unsigned int)BOOT_START_ADDR, (unsigned int)BOOT_END_ADDR);
    printf("[boot] APP region: 0x%08X - 0x%08X\n", (unsigned int)APP_START_ADDR, (unsigned int)APP_END_ADDR);

    IAP_Flash_Init();
    force_stay_in_boot = Boot_IsForceStayRequested();
    app_valid = IAP_IsValidApp();

    if (force_stay_in_boot != 0U)
    {
        printf("[boot] PF11/SW3 is low, forcing stay in bootloader...\n");
    }
    else if (app_valid != 0U)
    {
        printf("[boot] APP is valid, jumping to APP...\n");
        delay_ms(100);
        IAP_JumpToApp();
    }

    printf("[boot] No valid APP found, staying in bootloader.\n");
    if (app_valid == 0U)
    {
        Boot_PrepareSramVectorRemap();
        printf("[boot] SRAM vector remap ready for web IAP flash writer.\r\n");
    }
    printf("[boot] Starting HTTP server for firmware update...\n");
    IAP_HTTP_Init();
    printf("[boot] Waiting for browser connection: http://192.168.0.2:%u/\n", (unsigned int)IAP_HTTP_PORT);
    printf("[boot] Next step: open the web page and upload the AP binary with CRC.\n");
    printf("[boot] After upload completes, click the web reset button to run APP.\n");

    while (1)
    {
        loop();
    }
}
