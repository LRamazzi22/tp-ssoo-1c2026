#ifndef CPU_MAIN_H
#define CPU_MAIN_H

#include <stdint.h>

extern char* instruccion_a_decodificar;
extern int cpu_cliente_kernel_memory;
extern uint32_t pid_en_ejecucion;
extern int cpu_cliente_kernel_scheduler;

#endif // CPU_MAIN_H