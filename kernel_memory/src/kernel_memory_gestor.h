#ifndef KERNEL_MEMORY_GESTOR_H_
#define KERNEL_MEMORY_GESTOR_H_

#include <utils/utils.h>

extern t_config* config;
extern t_log* logger;

//valores de los config
extern char* KERNEL_MEMORY_PUERTO;
extern int   SEGMENT_MAX_SIZE;
extern int   INSTRUCTION_DELAY;
extern int   COMPACTION_DELAY;
extern char *ALLOCATION_STRATEGY;
extern char *SCRIPTS_BASEPATH;
 
// File descriptors de cada conexión
extern int kernel_memory_server;
extern int scheduler_cliente;
extern int memory_stick_cliente;
extern int cpu_cliente;
extern int swap_cliente;

#endif