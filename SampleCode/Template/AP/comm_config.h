#ifndef __COMM_CONFIG_H__
#define __COMM_CONFIG_H__

/*
 * Direct Ethernet connection reference:
 * MCU static network:
 *   - IP      : 192.168.0.2
 *   - Mask    : 255.255.255.0
 *   - Gateway : 192.168.0.1
 *   - TCP port: 80
 *
 * PC static network (direct cable):
 *   - IP      : 192.168.0.10 (same subnet, must not duplicate MCU IP)
 *   - Mask    : 255.255.255.0
 *   - Gateway : empty or 192.168.0.1
 *   - Connect : 192.168.0.2:80
 */

/* APP HTTP server network configuration */
#ifndef TCP_SERVER_PORT
#define TCP_SERVER_PORT              (80U)
#endif

#ifndef TCP_SERVER_IP_A
#define TCP_SERVER_IP_A              (192U)
#endif

#ifndef TCP_SERVER_IP_B
#define TCP_SERVER_IP_B              (168U)
#endif

#ifndef TCP_SERVER_IP_C
#define TCP_SERVER_IP_C              (0U)
#endif

#ifndef TCP_SERVER_IP_D
#define TCP_SERVER_IP_D              (2U)
#endif

#ifndef TCP_SERVER_GW_A
#define TCP_SERVER_GW_A              (192U)
#endif

#ifndef TCP_SERVER_GW_B
#define TCP_SERVER_GW_B              (168U)
#endif

#ifndef TCP_SERVER_GW_C
#define TCP_SERVER_GW_C              (0U)
#endif

#ifndef TCP_SERVER_GW_D
#define TCP_SERVER_GW_D              (1U)
#endif

#ifndef TCP_SERVER_MASK_A
#define TCP_SERVER_MASK_A            (255U)
#endif

#ifndef TCP_SERVER_MASK_B
#define TCP_SERVER_MASK_B            (255U)
#endif

#ifndef TCP_SERVER_MASK_C
#define TCP_SERVER_MASK_C            (255U)
#endif

#ifndef TCP_SERVER_MASK_D
#define TCP_SERVER_MASK_D            (0U)
#endif

#endif /* __COMM_CONFIG_H__ */
