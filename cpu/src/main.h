#include "cpu_gestor.h"
#include "inicializar_cpu.h"
 
t_log* logger;
t_config* config;
 
char *KERNEL_SCHEDULER_IP;
char *KERNEL_SCHEDULER_PUERTO;
char *KERNEL_MEMORY_IP;
char *KERNEL_MEMORY_PUERTO;
char *MEMORY_STICK_IP;
char *MEMORY_STICK_PUERTO;
 
int cpu_cliente_kernel_memory;
int cpu_cliente_scheduler;
int cpu_cliente_memory_stick;