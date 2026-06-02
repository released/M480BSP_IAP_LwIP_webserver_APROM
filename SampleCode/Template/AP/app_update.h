#ifndef __APP_UPDATE_H__
#define __APP_UPDATE_H__

#include <stdint.h>
#include "../memory_map.h"

#define AP_APP_START_ADDR        (APP_START_ADDR)
#define AP_APP_END_ADDR          (APP_END_ADDR)
#define AP_APP_CHECKSUM_ADDR     (APP_CHECKSUM_ADDR)

int32_t APP_InvalidateChecksum(void);
void APP_InvalidateChecksumAndReset(void);
void APP_RequestResetToBootloader(void);
void APP_ResetSystem(void);

#endif /* __APP_UPDATE_H__ */
