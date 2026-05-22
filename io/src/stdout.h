#ifndef STDOUT_H_
#define STDOUT_H_

#include <commons/log.h>
#include <commons/config.h>

void iniciar_interfaz_stdout(int fd_kernel, t_log* logger, t_config* config);

#endif 