#include <utils/protocol.h>

#include <string.h>
#include <sys/socket.h>

static const char* NOMBRES_MODULOS[] = {
    [MODULO_KERNEL_SCHEDULER] = "KERNEL_SCHEDULER",
    [MODULO_KERNEL_MEMORY]    = "KERNEL_MEMORY",
    [MODULO_CPU]              = "CPU",
    [MODULO_MEMORY_STICK]     = "MEMORY_STICK",
    [MODULO_IO]               = "IO",
    [MODULO_SWAP]             = "SWAP",
};

const char* nombre_modulo(t_tipo_modulo tipo) {
    return NOMBRES_MODULOS[tipo];
}

// Wire format:
//   Client -> Server: [uint8_t tipo] [uint32_t id_len] [char[id_len] identificador]
//   Server -> Client: [uint8_t resultado] (0 = OK)

int enviar_handshake(int socket_fd, t_tipo_modulo tipo, const char* identificador) {
    uint8_t tipo_byte = (uint8_t)tipo;
    if (send(socket_fd, &tipo_byte, sizeof(tipo_byte), 0) <= 0) return -1;

    uint32_t id_len = (identificador != NULL) ? (uint32_t)strlen(identificador) : 0;
    if (send(socket_fd, &id_len, sizeof(id_len), 0) <= 0) return -1;

    if (id_len > 0) {
        if (send(socket_fd, identificador, id_len, 0) <= 0) return -1;
    }

    uint8_t respuesta;
    if (recv(socket_fd, &respuesta, sizeof(respuesta), MSG_WAITALL) <= 0) return -1;

    return (respuesta == 0) ? 0 : -1;
}

int recibir_handshake(int socket_fd, t_tipo_modulo* tipo, char* identificador, size_t max_id_len) {
    uint8_t tipo_byte;
    if (recv(socket_fd, &tipo_byte, sizeof(tipo_byte), MSG_WAITALL) <= 0) return -1;
    *tipo = (t_tipo_modulo)tipo_byte;

    uint32_t id_len;
    if (recv(socket_fd, &id_len, sizeof(id_len), MSG_WAITALL) <= 0) return -1;

    if (id_len > 0 && identificador != NULL && max_id_len > 0) {
        uint32_t to_read = (id_len < (uint32_t)(max_id_len - 1)) ? id_len : (uint32_t)(max_id_len - 1);
        if (recv(socket_fd, identificador, to_read, MSG_WAITALL) <= 0) return -1;
        identificador[to_read] = '\0';

        // Descartar bytes sobrantes si el identificador era más largo que el buffer
        uint32_t remaining = id_len - to_read;
        while (remaining > 0) {
            char discard[256];
            uint32_t chunk = (remaining < sizeof(discard)) ? remaining : sizeof(discard);
            if (recv(socket_fd, discard, chunk, MSG_WAITALL) <= 0) return -1;
            remaining -= chunk;
        }
    } else if (id_len > 0) {
        // No se proveyó buffer, descartar datos
        uint32_t remaining = id_len;
        while (remaining > 0) {
            char discard[256];
            uint32_t chunk = (remaining < sizeof(discard)) ? remaining : sizeof(discard);
            if (recv(socket_fd, discard, chunk, MSG_WAITALL) <= 0) return -1;
            remaining -= chunk;
        }
    }

    if (identificador != NULL && id_len == 0) {
        identificador[0] = '\0';
    }

    // Enviar OK
    uint8_t respuesta = 0;
    send(socket_fd, &respuesta, sizeof(respuesta), 0);

    return 0;
}
