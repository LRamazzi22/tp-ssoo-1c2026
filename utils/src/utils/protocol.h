#ifndef UTILS_PROTOCOL_H_
#define UTILS_PROTOCOL_H_

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef enum {
    MODULO_KERNEL_SCHEDULER,
    MODULO_KERNEL_MEMORY,
    MODULO_CPU,
    MODULO_MEMORY_STICK,
    MODULO_IO,
    MODULO_SWAP,
} t_tipo_modulo;

/**
 * Envía un handshake al servidor identificándose como el módulo indicado.
 * @param identificador Identificador opcional (ej: ID de CPU, tipo de IO). Puede ser NULL.
 * @return 0 si el handshake fue exitoso, -1 en caso de error.
 */
int enviar_handshake(int socket_fd, t_tipo_modulo tipo, const char* identificador);

/**
 * Recibe un handshake de un cliente.
 * @param tipo [out] Tipo de módulo que se conectó.
 * @param identificador [out] Buffer donde se almacenará el identificador. Puede ser NULL.
 * @param max_id_len Tamaño máximo del buffer de identificador.
 * @return 0 si se recibió correctamente, -1 en caso de error.
 */
int recibir_handshake(int socket_fd, t_tipo_modulo* tipo, char* identificador, size_t max_id_len);

/**
 * Retorna el nombre legible del módulo.
 */
const char* nombre_modulo(t_tipo_modulo tipo);

#endif
