/**
 * @file
 * lwIP Options Configuration for AP HTTP application
 */
#ifndef __LWIPOPTS_H__
#define __LWIPOPTS_H__

#include <stdlib.h>

#define NO_SYS                          1
#define MEM_ALIGNMENT                   4
#define LWIP_STATS                      0
#define LWIP_SOCKET_SET_ERRNO           0

#define LWIP_RAND()                     ((u32_t)rand())

#define LWIP_DNS                        0
#define LWIP_DHCP                       0
#define LWIP_AUTOIP                     0
#define LWIP_IGMP                       0
#define LWIP_ICMP                       0
#define LWIP_UDP                        0
#define LWIP_RAW                        0
#define LWIP_SOCKET                     0
#define LWIP_NETCONN                    0
#define LWIP_POSIX_SOCKETS_IO_NAMES     0
#define SO_REUSE                        1

#define MEM_SIZE                        10000

#endif /* __LWIPOPTS_H__ */
