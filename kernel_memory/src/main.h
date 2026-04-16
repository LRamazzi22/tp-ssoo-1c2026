#ifndef MAIN_H_
#define MAIN_H_

#include <pthread.h>
#include "kernel_memory_gestor.h"
#include "inicializar_memory.h"
#include "atender_mensajes.h"

t_config* config;
t_log* logger;

//valores de los config
char* KERNEL_MEMORY_PUERTO;
int SEGMENT_MAX_SIZE;
int INSTRUCTION_DELAY;
int COMPACTION_DELAY;
char* ALLOCATION_STRATEGY;
char* SCRIPTS_BASEPATH;
 
// File descriptors de cada conexión
int kernel_memory_server;
int scheduler_cliente;
int memory_stick_cliente;
int cpu_cliente;
int swap_cliente;

#endif