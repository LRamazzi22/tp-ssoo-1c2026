#ifndef MEMORY_STICK_GESTOR_H_
#define MEMORY_STICK_GESTOR_H_
 
#include <utils/utils.h>
 
extern t_log* logger;
extern t_config* config;
 
extern char* KERNEL_MEMORY_IP;
extern char* KERNEL_MEMORY_PUERTO;
extern char* MEMORY_STICK_PUERTO;
extern int MEMORY_DELAY;
 
extern int memory_stick_server;
extern int memory_stick_cliente_kernel_memory;
extern int cpu_cliente;
 
#endif /* MEMORY_STICK_GESTOR_H_ */