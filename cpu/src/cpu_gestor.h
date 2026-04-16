#ifndef CPU_GESTOR_H_
#define CPU_GESTOR_H_
 
#include <utils/utils.h>
 
extern t_log    *logger;
extern t_config *config;
 
extern char *KERNEL_SCHEDULER_IP;
extern char *KERNEL_SCHEDULER_PUERTO;
extern char *KERNEL_MEMORY_IP;
extern char *KERNEL_MEMORY_PUERTO;
extern char *MEMORY_STICK_IP;
extern char *MEMORY_STICK_PUERTO;
 
extern int cpu_cliente_kernel_memory;
extern int cpu_cliente_scheduler;
extern int cpu_cliente_memory_stick;
 
#endif /* CPU_GESTOR_H_ */