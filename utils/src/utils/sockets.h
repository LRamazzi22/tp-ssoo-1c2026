#ifndef UTILS_SOCKETS_H_
#define UTILS_SOCKETS_H_

#include <commons/log.h>

int iniciar_servidor(t_log* logger, const char* puerto);
int esperar_cliente(t_log* logger, int servidor_fd);
int crear_conexion(t_log* logger, const char* ip, const char* puerto);
void liberar_conexion(int socket_fd);

#endif
