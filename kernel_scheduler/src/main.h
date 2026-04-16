#ifndef MAIN_H_
#define MAIN_H_
 
#include <utils/utils.h>
#include <pthread.h>
#include "scheduler_gestor.h"
#include "inicializar_scheduler.h"
#include "atender_mensajes.h"

t_log    *logger;
t_config *config;

char *KERNEL_MEMORY_IP;
char *KERNEL_MEMORY_PUERTO;
char *KERNEL_SCHEDULER_PUERTO;
char *PLANIFICATION_ALGORITHM;
int   RR_QUANTUM;
int   SUSPENSION_TIMEOUT;

int kernel_scheduler_server;
int scheduler_cliente_kernel_memory;
int cpu_cliente;
int io_cliente;
 
#endif /* MAIN_H_ */