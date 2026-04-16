#ifndef IO_H_
#define IO_H_
 
#include <utils/utils.h>
 
extern t_log    *logger;
extern t_config *config;
 
extern char *KERNEL_SCHEDULER_IP;
extern char *KERNEL_SCHEDULER_PUERTO;
 
// Tipo de IO leído de argv: "STDIN", "STDOUT" o "SLEEP"
extern char *tipo_io;
 
extern int io_cliente_scheduler;
 
#endif /* IO_H_ */