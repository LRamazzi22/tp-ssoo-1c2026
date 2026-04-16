#ifndef SWAP_GESTOR_H_
#define SWAP_GESTOR_H_
 
#include <utils/utils.h>
 
extern t_log* logger;
extern t_config* config;
 
extern char* KERNEL_MEMORY_IP;
extern char* KERNEL_MEMORY_PUERTO;
extern char* SWAP_FILE_PATH;
extern int SWAP_FILE_SIZE;
extern int BLOCK_SIZE;
 
extern int swap_cliente_kernel_memory;
 
#endif /* SWAP_GESTOR_H_ */