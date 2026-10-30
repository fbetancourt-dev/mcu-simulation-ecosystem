#include "callbacks.h"
#include "arch_callbacks.h"

DEFAULT_INT_HANDLER1(int32_t tlib_find_best_interrupt, void)
DEFAULT_VOID_HANDLER1(void tlib_acknowledge_interrupt, int32_t number)
DEFAULT_VOID_HANDLER1(void tlib_on_cpu_halted, void)
DEFAULT_VOID_HANDLER1(void tlib_on_cpu_power_down, void)
