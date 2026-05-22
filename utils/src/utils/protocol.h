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

int enviar_handshake(int socket_fd, t_tipo_modulo tipo, const char* identificador);

int recibir_handshake(int socket_fd, t_tipo_modulo* tipo, char* identificador, size_t max_id_len);

const char* nombre_modulo(t_tipo_modulo tipo);

#endif
