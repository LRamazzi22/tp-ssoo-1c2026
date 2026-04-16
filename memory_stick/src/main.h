#ifndef MAIN_H_
#define MAIN_H_
 
#include <utils/utils.h>
#include "memory_stick_gestor.h"
#include "inicializar_memory_stick.h"
#include "atender_mensajes.h"
 
t_log* logger;
t_config* config;

char* KERNEL_MEMORY_IP;
char* KERNEL_MEMORY_PUERTO;
char* MEMORY_STICK_PUERTO;
int MEMORY_DELAY;

int memory_stick_server;
int memory_stick_cliente_kernel_memory;
int cpu_cliente;
 
#endif /* MAIN_H_ */