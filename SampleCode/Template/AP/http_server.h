#ifndef __HTTP_SERVER_H__
#define __HTTP_SERVER_H__

void HTTP_SERVER_Init(void);
void HTTP_SERVER_Poll(void);
void HTTP_SERVER_SampleTelemetry(void);
uint32_t HTTP_SERVER_GetUptimeSeconds(void);

#endif /* __HTTP_SERVER_H__ */
