/**
 ******************************************************************************
 * @file     http_server.c
 * @brief    AP HTTP server - GPIO, ADC and PWM dashboard
 ******************************************************************************
 */
#include <stdio.h>
#include <string.h>
#include "NuMicro.h"

#include "comm_config.h"
#include "app_update.h"
#include "http_server.h"

#include "lwip/opt.h"
#include "lwip/init.h"
#include "lwip/ip_addr.h"
#include "lwip/timeouts.h"
#include "lwip/tcp.h"
#include "lwip/pbuf.h"
#include "netif/ethernetif.h"
#include "netif/m480_eth.h"

extern uint32_t get_tick(void);
extern const char *http_get_file(const char *name, uint32_t *len);
extern volatile uint32_t g_app_uptime_seconds;

volatile uint16_t g_adc0_value = 0U;
volatile uint16_t g_adc1_value = 0U;
volatile uint16_t g_adc_bg_raw = 0U;
volatile uint32_t g_adc0_mv = 0U;
volatile uint32_t g_adc1_mv = 0U;
volatile uint32_t g_adc_vref_mv = 3300U;
volatile uint8_t g_gpio_out_state = 0U;
volatile uint8_t g_gpio_in_state = 0U;
volatile uint32_t g_pwm_freq = 1000U;
volatile uint32_t g_pwm_duty = 50U;

struct http_state
{
    const char *tx_ptr;
    uint32_t tx_left;
    char response_buf[256];
};

static struct netif s_netif;
static struct tcp_pcb *s_listen_pcb = (struct tcp_pcb *)0;
static uint8_t s_http_inited = 0U;
static int8_t s_tcp_link_up = -1;
static uint32_t s_link_poll_tick = 0U;
unsigned char my_mac_addr[6] = {0x00U, 0x00U, 0x00U, 0x55U, 0x66U, 0x77U};

#ifndef TCP_LINK_POLL_PERIOD_MS
#define TCP_LINK_POLL_PERIOD_MS    (100U)
#endif

#define ADC_BG_TYPICAL_MV          (1200UL)
#define ADC_FULL_SCALE_COUNTS      (4095UL)

static void ConfigRmiiPins(void)
{
    SYS_UnlockReg();
    CLK_EnableModuleClock(EMAC_MODULE);
    CLK_SetModuleClock(EMAC_MODULE, 0U, CLK_CLKDIV3_EMAC(127));

    SYS->GPA_MFPL |= SYS_GPA_MFPL_PA6MFP_EMAC_RMII_RXERR | SYS_GPA_MFPL_PA7MFP_EMAC_RMII_CRSDV;
    SYS->GPC_MFPL |= SYS_GPC_MFPL_PC6MFP_EMAC_RMII_RXD1 | SYS_GPC_MFPL_PC7MFP_EMAC_RMII_RXD0;
    SYS->GPC_MFPH |= SYS_GPC_MFPH_PC8MFP_EMAC_RMII_REFCLK;
    SYS->GPE_MFPH |= SYS_GPE_MFPH_PE8MFP_EMAC_RMII_MDC |
                     SYS_GPE_MFPH_PE9MFP_EMAC_RMII_MDIO |
                     SYS_GPE_MFPH_PE10MFP_EMAC_RMII_TXD0 |
                     SYS_GPE_MFPH_PE11MFP_EMAC_RMII_TXD1 |
                     SYS_GPE_MFPH_PE12MFP_EMAC_RMII_TXEN;

    PE->SLEWCTL = (GPIO_SLEWCTL_HIGH << GPIO_SLEWCTL_HSREN10_Pos) |
                  (GPIO_SLEWCTL_HIGH << GPIO_SLEWCTL_HSREN11_Pos) |
                  (GPIO_SLEWCTL_HIGH << GPIO_SLEWCTL_HSREN12_Pos);
    SYS_LockReg();
}

static void ConfigGPIOPins(void)
{
    SYS_UnlockReg();
    SYS->GPG_MFPH = (SYS->GPG_MFPH & ~(SYS_GPG_MFPH_PG15MFP_Msk)) | SYS_GPG_MFPH_PG15MFP_GPIO;
    SYS->GPH_MFPL = (SYS->GPH_MFPL & ~(SYS_GPH_MFPL_PH1MFP_Msk)) | SYS_GPH_MFPL_PH1MFP_GPIO;
    SYS_LockReg();

    GPIO_SetMode(PG, BIT15, GPIO_MODE_INPUT);
    GPIO_SetMode(PH, BIT1, GPIO_MODE_OUTPUT);

    g_gpio_out_state = 0U;
    PH1 = 1U;
}

static void ConfigADCPins(void)
{
    SYS->GPB_MFPH &= ~(SYS_GPB_MFPH_PB8MFP_Msk | SYS_GPB_MFPH_PB9MFP_Msk);
    SYS->GPB_MFPH |= SYS_GPB_MFPH_PB8MFP_EADC0_CH8 | SYS_GPB_MFPH_PB9MFP_EADC0_CH9;

    GPIO_DISABLE_DIGITAL_PATH(PB, BIT8 | BIT9);
}

static void ConfigPWMPin(void)
{
    SYS->GPB_MFPL = (SYS->GPB_MFPL & ~SYS_GPB_MFPL_PB6MFP_Msk) | SYS_GPB_MFPL_PB6MFP_EPWM1_CH5;
}

static void InitADC(void)
{
    CLK_EnableModuleClock(EADC_MODULE);

    EADC_Open(EADC, EADC_CTL_DIFFEN_SINGLE_END);
    EADC_ConfigSampleModule(EADC, 0U, EADC_SOFTWARE_TRIGGER, 8U);
    EADC_ConfigSampleModule(EADC, 1U, EADC_SOFTWARE_TRIGGER, 9U);
    EADC_SetExtendSampleTime(EADC, 0U, 0x3FU);
    EADC_SetExtendSampleTime(EADC, 1U, 0x3FU);
    EADC_SetExtendSampleTime(EADC, 16U, 0x0FU);
}

static void SampleADCInputs(void)
{
    uint32_t timeout_cnt;
    uint32_t module_mask;
    uint32_t vref_mv;

    module_mask = BIT0 | BIT1 | BIT16;

    EADC_START_CONV(EADC, module_mask);

    timeout_cnt = 120000UL;
    while (((EADC_GET_DATA_VALID_FLAG(EADC, module_mask) & module_mask) != module_mask) &&
           (timeout_cnt > 0UL))
    {
        timeout_cnt--;
    }

    if (timeout_cnt == 0UL)
    {
        g_adc0_value = 0U;
        g_adc1_value = 0U;
        g_adc_bg_raw = 0U;
        g_adc0_mv = 0U;
        g_adc1_mv = 0U;
        return;
    }

    g_adc0_value = (uint16_t)EADC_GET_CONV_DATA(EADC, 0U);
    g_adc1_value = (uint16_t)EADC_GET_CONV_DATA(EADC, 1U);
    g_adc_bg_raw = (uint16_t)EADC_GET_CONV_DATA(EADC, 16U);

    if (g_adc_bg_raw != 0U)
    {
        vref_mv = (ADC_BG_TYPICAL_MV * ADC_FULL_SCALE_COUNTS) / (uint32_t)g_adc_bg_raw;
        g_adc_vref_mv = vref_mv;
    }
    else
    {
        g_adc_vref_mv = 3300U;
    }

    g_adc0_mv = ((uint32_t)g_adc0_value * g_adc_vref_mv) / ADC_FULL_SCALE_COUNTS;
    g_adc1_mv = ((uint32_t)g_adc1_value * g_adc_vref_mv) / ADC_FULL_SCALE_COUNTS;
}

static void InitPWM(void)
{
    CLK_EnableModuleClock(EPWM1_MODULE);
    CLK_SetModuleClock(EPWM1_MODULE, CLK_CLKSEL2_EPWM1SEL_PCLK1, 0U);

    ConfigPWMPin();

    EPWM_ConfigOutputChannel(EPWM1, 5U, g_pwm_freq, g_pwm_duty);
    EPWM_EnableOutput(EPWM1, EPWM_CH_5_MASK);
    EPWM_Start(EPWM1, EPWM_CH_5_MASK);
}

static void UpdatePWM(void)
{
    if (g_pwm_freq < 100U)
    {
        g_pwm_freq = 100U;
    }
    else if (g_pwm_freq > 10000U)
    {
        g_pwm_freq = 10000U;
    }

    if (g_pwm_duty > 100U)
    {
        g_pwm_duty = 100U;
    }

    EPWM_ConfigOutputChannel(EPWM1, 5U, g_pwm_freq, g_pwm_duty);
}

static void PrepareResponse(struct http_state *hs, const char *payload, uint32_t payload_len)
{
    hs->tx_ptr = payload;
    hs->tx_left = payload_len;
}

static void PrepareStatusResponse(struct http_state *hs)
{
    int len;

    len = snprintf(
        hs->response_buf,
        sizeof(hs->response_buf),
        "HTTP/1.0 200 OK\r\n"
        "Content-Type: application/json\r\n"
        "Cache-Control: no-cache\r\n"
        "\r\n"
        "{\"adc0\":%u,\"adc1\":%u,\"adc0_mv\":%lu,\"adc1_mv\":%lu,\"adc_bg_raw\":%u,\"adc_vref_mv\":%lu,\"gpio_out\":%u,\"gpio_in\":%u,\"pwm_freq\":%u,\"pwm_duty\":%u,\"uptime_sec\":%lu}",
        (unsigned int)g_adc0_value,
        (unsigned int)g_adc1_value,
        (unsigned long)g_adc0_mv,
        (unsigned long)g_adc1_mv,
        (unsigned int)g_adc_bg_raw,
        (unsigned long)g_adc_vref_mv,
        (unsigned int)g_gpio_out_state,
        (unsigned int)g_gpio_in_state,
        (unsigned int)g_pwm_freq,
        (unsigned int)g_pwm_duty,
        (unsigned long)g_app_uptime_seconds);

    if (len < 0)
    {
        len = 0;
        hs->response_buf[0] = '\0';
    }
    else if ((uint32_t)len >= (uint32_t)sizeof(hs->response_buf))
    {
        len = (int)(sizeof(hs->response_buf) - 1U);
        hs->response_buf[len] = '\0';
    }

    PrepareResponse(hs, hs->response_buf, (uint32_t)len);
}

static void PrepareBootResponse(struct http_state *hs, int32_t status)
{
    int len;

    if (status == 0)
    {
        len = snprintf(
            hs->response_buf,
            sizeof(hs->response_buf),
            "HTTP/1.0 200 OK\r\n"
            "Content-Type: application/json\r\n"
            "Cache-Control: no-cache\r\n"
            "\r\n"
            "{\"status\":\"ok\",\"message\":\"APP checksum invalidated. Rebooting to bootloader.\"}");
    }
    else
    {
        len = snprintf(
            hs->response_buf,
            sizeof(hs->response_buf),
            "HTTP/1.0 500 Internal Server Error\r\n"
            "Content-Type: application/json\r\n"
            "Cache-Control: no-cache\r\n"
            "\r\n"
            "{\"status\":\"error\",\"message\":\"Failed to invalidate APP checksum.\"}");
    }

    if (len < 0)
    {
        len = 0;
        hs->response_buf[0] = '\0';
    }
    else if ((uint32_t)len >= (uint32_t)sizeof(hs->response_buf))
    {
        len = (int)(sizeof(hs->response_buf) - 1U);
        hs->response_buf[len] = '\0';
    }

    hs->tx_ptr = hs->response_buf;
    hs->tx_left = (uint32_t)len;
}

static err_t http_send_data(struct tcp_pcb *pcb, struct http_state *hs)
{
    err_t err;
    u16_t send_len;

    if (hs->tx_left > (uint32_t)tcp_sndbuf(pcb))
    {
        send_len = tcp_sndbuf(pcb);
    }
    else
    {
        send_len = (u16_t)hs->tx_left;
    }

    err = tcp_write(pcb, hs->tx_ptr, send_len, TCP_WRITE_FLAG_COPY);
    if (err == ERR_OK)
    {
        hs->tx_ptr += send_len;
        hs->tx_left -= send_len;
    }

    return err;
}

static void http_close_conn(struct tcp_pcb *pcb, struct http_state *hs)
{
    if (hs != (struct http_state *)0)
    {
        mem_free(hs);
    }

    tcp_arg(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_err(pcb, NULL);
    tcp_close(pcb);
}

static void http_conn_err(void *arg, err_t err)
{
    struct http_state *hs;

    hs = (struct http_state *)arg;
    if (hs != (struct http_state *)0)
    {
        mem_free(hs);
    }

    (void)err;
}

static err_t http_sent(void *arg, struct tcp_pcb *pcb, u16_t len)
{
    struct http_state *hs;

    hs = (struct http_state *)arg;
    if (hs == (struct http_state *)0)
    {
        return ERR_OK;
    }

    if (hs->tx_left > 0U)
    {
        http_send_data(pcb, hs);
    }
    else
    {
        http_close_conn(pcb, hs);
    }

    (void)len;
    return ERR_OK;
}

static uint32_t CopyRequest(struct pbuf *p, char *buffer, uint32_t buffer_len)
{
    uint16_t copy_len;

    if (buffer_len == 0U)
    {
        return 0U;
    }

    copy_len = p->tot_len;
    if ((uint32_t)copy_len >= buffer_len)
    {
        copy_len = (uint16_t)(buffer_len - 1U);
    }

    pbuf_copy_partial(p, buffer, copy_len, 0U);
    buffer[copy_len] = '\0';
    return (uint32_t)copy_len;
}

static int32_t ParseUintField(const char *request, const char *field_name, uint32_t *value)
{
    const char *pos;
    uint32_t result;

    pos = strstr(request, field_name);
    if (pos == (const char *)0)
    {
        return -1;
    }

    pos += strlen(field_name);
    result = 0U;
    if ((*pos < '0') || (*pos > '9'))
    {
        return -1;
    }

    while ((*pos >= '0') && (*pos <= '9'))
    {
        result = (result * 10U) + (uint32_t)(*pos - '0');
        pos++;
    }

    *value = result;
    return 0;
}

static int32_t ParseGpioStateField(const char *request, uint8_t *state)
{
    const char *pos;

    pos = strstr(request, "state=");
    if (pos == (const char *)0)
    {
        return -1;
    }

    pos += 6;
    if ((*pos == '1') || (strncmp(pos, "on", 2) == 0))
    {
        *state = 1U;
        return 0;
    }

    if ((*pos == '0') || (strncmp(pos, "off", 3) == 0))
    {
        *state = 0U;
        return 0;
    }

    return -1;
}

static err_t http_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    struct http_state *hs;
    uint32_t file_len;
    const char *file_data;
    char request_buf[1024];
    uint32_t freq;
    uint32_t duty;
    int32_t boot_status;
    uint8_t gpio_state;

    hs = (struct http_state *)arg;
    freq = 0U;
    duty = 0U;
    boot_status = -1;
    gpio_state = 0U;

    if ((err != ERR_OK) || (p == (struct pbuf *)0))
    {
        if (p != (struct pbuf *)0)
        {
            pbuf_free(p);
        }

        if (pcb != (struct tcp_pcb *)0)
        {
            http_close_conn(pcb, hs);
        }

        return ERR_ABRT;
    }

    if (hs == (struct http_state *)0)
    {
        pbuf_free(p);
        http_close_conn(pcb, (struct http_state *)0);
        return ERR_OK;
    }

    tcp_recved(pcb, p->tot_len);
    CopyRequest(p, request_buf, sizeof(request_buf));

    if (strncmp(request_buf, "GET /status", 11) == 0)
    {
        PrepareStatusResponse(hs);
    }
    else if (strncmp(request_buf, "POST /gpio", 10) == 0)
    {
        if (ParseGpioStateField(request_buf, &gpio_state) == 0)
        {
            g_gpio_out_state = gpio_state;
            PH1 = (g_gpio_out_state != 0U) ? 0U : 1U;
            printf("[HTTP] LED_Y request: %s, PH1=%u\r\n",
                   (g_gpio_out_state != 0U) ? "ON" : "OFF",
                   (unsigned int)PH1);
        }
        else
        {
            printf("[HTTP] LED_Y request parse failed, keeping state=%u, req_len=%lu\r\n",
                   (unsigned int)g_gpio_out_state,
                   (unsigned long)strlen(request_buf));
        }
        PrepareStatusResponse(hs);
    }
    else if (strncmp(request_buf, "POST /pwm", 9) == 0)
    {
        if (ParseUintField(request_buf, "freq=", &freq) == 0)
        {
            g_pwm_freq = freq;
        }

        if (ParseUintField(request_buf, "duty=", &duty) == 0)
        {
            g_pwm_duty = duty;
        }

        UpdatePWM();
        PrepareStatusResponse(hs);
    }
    else if (strncmp(request_buf, "POST /boot", 10) == 0)
    {
        boot_status = APP_InvalidateChecksum();
        PrepareBootResponse(hs, boot_status);
        if (boot_status == 0)
        {
            APP_RequestResetToBootloader();
        }
    }
    else if ((strncmp(request_buf, "GET / ", 6) == 0) ||
             (strncmp(request_buf, "GET /HTTP", 9) == 0))
    {
        file_data = http_get_file("/index.html", &file_len);
        PrepareResponse(hs, file_data, file_len);
    }
    else
    {
        file_data = http_get_file("/404.html", &file_len);
        PrepareResponse(hs, file_data, file_len);
    }

    http_send_data(pcb, hs);
    tcp_output(pcb);
    tcp_sent(pcb, http_sent);
    pbuf_free(p);
    return ERR_OK;
}

static err_t http_accept(void *arg, struct tcp_pcb *pcb, err_t err)
{
    struct http_state *hs;

    (void)arg;

    if ((err != ERR_OK) || (pcb == (struct tcp_pcb *)0))
    {
        return ERR_VAL;
    }

    hs = (struct http_state *)mem_malloc(sizeof(struct http_state));
    if (hs == (struct http_state *)0)
    {
        return ERR_MEM;
    }

    memset(hs, 0, sizeof(struct http_state));

    tcp_arg(pcb, hs);
    tcp_recv(pcb, http_recv);
    tcp_err(pcb, http_conn_err);
    tcp_sent(pcb, http_sent);

    return ERR_OK;
}

void HTTP_SERVER_Init(void)
{
    ip_addr_t ipaddr;
    ip_addr_t netmask;
    ip_addr_t gateway;
    err_t err;
    int link_up;

    if (s_http_inited != 0U)
    {
        return;
    }

    ConfigRmiiPins();
    ConfigGPIOPins();
    ConfigADCPins();
    InitADC();
    InitPWM();

    IP4_ADDR(&gateway, TCP_SERVER_GW_A, TCP_SERVER_GW_B, TCP_SERVER_GW_C, TCP_SERVER_GW_D);
    IP4_ADDR(&ipaddr, TCP_SERVER_IP_A, TCP_SERVER_IP_B, TCP_SERVER_IP_C, TCP_SERVER_IP_D);
    IP4_ADDR(&netmask, TCP_SERVER_MASK_A, TCP_SERVER_MASK_B, TCP_SERVER_MASK_C, TCP_SERVER_MASK_D);

    lwip_init();
    netif_add(&s_netif, &ipaddr, &netmask, &gateway, NULL, ethernetif_init, netif_input);
    netif_set_default(&s_netif);
    netif_set_up(&s_netif);

    link_up = ETH_update_link_state();
    if (link_up > 0)
    {
        netif_set_link_up(&s_netif);
        s_tcp_link_up = 1;
    }
    else
    {
        netif_set_link_down(&s_netif);
        s_tcp_link_up = 0;
    }

    NVIC_EnableIRQ(EMAC_TX_IRQn);
    NVIC_EnableIRQ(EMAC_RX_IRQn);

    s_listen_pcb = tcp_new();
    if (s_listen_pcb == (struct tcp_pcb *)0)
    {
        printf("[HTTP] tcp_new failed\r\n");
        return;
    }

    err = tcp_bind(s_listen_pcb, IP_ADDR_ANY, (u16_t)TCP_SERVER_PORT);
    if (err != ERR_OK)
    {
        printf("[HTTP] tcp_bind failed %d\r\n", (int)err);
        tcp_close(s_listen_pcb);
        s_listen_pcb = (struct tcp_pcb *)0;
        return;
    }

    s_listen_pcb = tcp_listen(s_listen_pcb);
    if (s_listen_pcb == (struct tcp_pcb *)0)
    {
        printf("[HTTP] tcp_listen failed\r\n");
        return;
    }

    tcp_accept(s_listen_pcb, http_accept);
    s_http_inited = 1U;
    s_link_poll_tick = get_tick();
    HTTP_SERVER_SampleTelemetry();

    printf("[HTTP] Server listening on port %u\r\n", (unsigned int)TCP_SERVER_PORT);
}

void HTTP_SERVER_SampleTelemetry(void)
{
    if (s_http_inited == 0U)
    {
        return;
    }

    SampleADCInputs();
    g_gpio_out_state = (PH1 == 0U) ? 1U : 0U;
    g_gpio_in_state = (PG15 == 0U) ? 1U : 0U;
}

uint32_t HTTP_SERVER_GetUptimeSeconds(void)
{
    return g_app_uptime_seconds;
}

void HTTP_SERVER_Poll(void)
{
    uint32_t now_tick;
    int link_up;

    if (s_http_inited == 0U)
    {
        return;
    }

    sys_check_timeouts();

    now_tick = get_tick();
    if ((uint32_t)(now_tick - s_link_poll_tick) < (uint32_t)TCP_LINK_POLL_PERIOD_MS)
    {
        return;
    }

    s_link_poll_tick = now_tick;

    link_up = ETH_update_link_state();
    if ((link_up > 0) && (s_tcp_link_up != 1))
    {
        netif_set_link_up(&s_netif);
        s_tcp_link_up = 1;
        printf("[HTTP] link up\r\n");
    }
    else if ((link_up <= 0) && (s_tcp_link_up != 0))
    {
        netif_set_link_down(&s_netif);
        s_tcp_link_up = 0;
        printf("[HTTP] link down\r\n");
    }
}
