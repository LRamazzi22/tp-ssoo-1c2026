#ifndef SCHEDULER_GESTOR_H_
#define SCHEDULER_GESTOR_H_
 
#include <utils/utils.h>

extern t_log    *logger;
extern t_config *config;
 
// Valores del config
extern char *KERNEL_MEMORY_IP;
extern char *KERNEL_MEMORY_PUERTO;
extern char *KERNEL_SCHEDULER_PUERTO;
extern char *PLANIFICATION_ALGORITHM;
extern int   RR_QUANTUM;
extern int   SUSPENSION_TIMEOUT;
 
// File descriptors
extern int kernel_scheduler_server;
extern int scheduler_cliente_kernel_memory;
extern int cpu_cliente;
extern int io_cliente;
 
#endif /* SCHEDULER_GESTOR_H_ */