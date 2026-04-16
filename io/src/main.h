#include "io_gestor.h"
#include "inicializar_io.h"
 
t_log* logger  = NULL;
t_config* config  = NULL;
 
char *KERNEL_SCHEDULER_IP;
char *KERNEL_SCHEDULER_PUERTO;
 
char *tipo_io;
 
int io_cliente_scheduler;