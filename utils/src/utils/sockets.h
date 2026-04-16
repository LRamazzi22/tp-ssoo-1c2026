#ifndef UTILS_SOCKETS_H_
#define UTILS_SOCKETS_H_

#include <commons/log.h>

/**
 * Inicia un servidor TCP en el puerto especificado.
 * @return File descriptor del servidor, o -1 en caso de error.
 */
int iniciar_servidor(t_log* logger, const char* puerto);

/**
 * Espera y acepta una conexión entrante.
 * @return File descriptor del cliente, o -1 en caso de error.
 */
int esperar_cliente(t_log* logger, int servidor_fd);

/**
 * Crea una conexión TCP al servidor especificado.
 * @return File descriptor de la conexión, o -1 en caso de error.
 */
int crear_conexion(t_log* logger, const char* ip, const char* puerto);

/**
 * Cierra una conexión.
 */
void liberar_conexion(int socket_fd);

#endif
