#include <utils/sockets.h>

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <netdb.h>
#include <sys/socket.h>

int iniciar_servidor(t_log* logger, const char* puerto) {
    struct addrinfo hints, *servinfo;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    int rv = getaddrinfo(NULL, puerto, &hints, &servinfo);
    if (rv != 0) {
        log_error(logger, "getaddrinfo: %s", gai_strerror(rv));
        return -1;
    }

    int server_fd = socket(servinfo->ai_family, servinfo->ai_socktype, servinfo->ai_protocol);
    if (server_fd == -1) {
        log_error(logger, "Error al crear socket servidor");
        freeaddrinfo(servinfo);
        return -1;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    if (bind(server_fd, servinfo->ai_addr, servinfo->ai_addrlen) == -1) {
        log_error(logger, "Error en bind del puerto %s", puerto);
        close(server_fd);
        freeaddrinfo(servinfo);
        return -1;
    }

    if (listen(server_fd, SOMAXCONN) == -1) {
        log_error(logger, "Error en listen");
        close(server_fd);
        freeaddrinfo(servinfo);
        return -1;
    }

    freeaddrinfo(servinfo);
    log_debug(logger, "Servidor escuchando en puerto %s", puerto);
    return server_fd;
}

int esperar_cliente(t_log* logger, int servidor_fd) {
    int client_fd = accept(servidor_fd, NULL, NULL);
    if (client_fd == -1) {
        log_error(logger, "Error en accept");
    }
    return client_fd;
}

int crear_conexion(t_log* logger, const char* ip, const char* puerto) {
    struct addrinfo hints, *servinfo;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    int rv = getaddrinfo(ip, puerto, &hints, &servinfo);
    if (rv != 0) {
        log_error(logger, "getaddrinfo: %s", gai_strerror(rv));
        return -1;
    }

    int socket_fd = socket(servinfo->ai_family, servinfo->ai_socktype, servinfo->ai_protocol);
    if (socket_fd == -1) {
        log_error(logger, "Error al crear socket");
        freeaddrinfo(servinfo);
        return -1;
    }

    if (connect(socket_fd, servinfo->ai_addr, servinfo->ai_addrlen) == -1) {
        log_error(logger, "Error al conectar a %s:%s", ip, puerto);
        close(socket_fd);
        freeaddrinfo(servinfo);
        return -1;
    }

    freeaddrinfo(servinfo);
    return socket_fd;
}

void liberar_conexion(int socket_fd) {
    close(socket_fd);
}
