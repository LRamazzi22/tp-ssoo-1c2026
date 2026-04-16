#ifndef SWAP_GESTOR_H_
#define SWAP_GESTOR_H_
 
#include <utils/utils.h>
#include "inicializar_swap.h"
 
t_log* logger;
t_config* config;

char* KERNEL_MEMORY_IP;
char* KERNEL_MEMORY_PUERTO;
char* SWAP_FILE_PATH;
int SWAP_FILE_SIZE;
int BLOCK_SIZE; 

int swap_cliente_kernel_memory;
 
#endif /* SWAP_GESTOR_H_ */