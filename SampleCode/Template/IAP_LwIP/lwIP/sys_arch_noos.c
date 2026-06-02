#include "NuMicro.h"
#include "lwip/opt.h"
#include "lwip/sys.h"

extern uint32_t get_tick(void);

/*
 * NO_SYS port helpers for lwIP core.
 * - sys_arch_protect/unprotect are used by lwIP memory and timeout modules.
 * - sys_now returns milliseconds.
 */
sys_prot_t sys_arch_protect(void)
{
    sys_prot_t primask;

    primask = (sys_prot_t)__get_PRIMASK();
    __disable_irq();
    return primask;
}

void sys_arch_unprotect(sys_prot_t pval)
{
    __set_PRIMASK((uint32_t)pval);
}

u32_t sys_now(void)
{
    return (u32_t)get_tick();
}
