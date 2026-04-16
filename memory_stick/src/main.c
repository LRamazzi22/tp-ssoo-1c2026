#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>

t_log* logger;
void* memoria;
int tamanio;

void* atender_cliente(void* arg) {
    int client_fd = *(int*)arg;
    free(arg);

    t_tipo_modulo tipo;
    char identificador[64];

    if (recibir_handshake(client_fd, &tipo, identificador, sizeof(identificador)) == -1) {
        log_error(logger, "Error al recibir handshake");
        liberar_conexion(client_fd);
        return NULL;
    }

    switch (tipo) {
        case MODULO_CPU:
            log_info(logger, "## CPU %s Conectada", identificador);
            break;
        default:
            log_warning(logger, "Módulo inesperado conectado: %s", nombre_modulo(tipo));
            break;
    }

    // Mantener conexión activa hasta desconexión
    // En futuros checkpoints se procesarán lecturas/escrituras
    char buf;
    while (recv(client_fd, &buf, 1, 0) > 0);

    liberar_conexion(client_fd);
    return NULL;
}

int main(int argc, char* argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Tamaño]\n", argv[0]);
        return EXIT_FAILURE;
    }

    char* tamanio_str = argv[2];
    tamanio = atoi(tamanio_str);

    t_config* config = config_create(argv[1]);
    if (config == NULL) {
        fprintf(stderr, "Error al leer archivo de configuración: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    logger = log_create("memory_stick.log", "MEMORY_STICK", true,
                         log_level_from_string(config_get_string_value(config, "LOG_LEVEL")));

    // Reservar memoria con malloc
    memoria = malloc(tamanio);
    if (memoria == NULL) {
        log_error(logger, "Error al reservar %d bytes de memoria", tamanio);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }
    memset(memoria, 0, tamanio);
    log_info(logger, "Memoria reservada: %d bytes", tamanio);

    // Conectar a Kernel Memory
    char* ip_km = config_get_string_value(config, "IP_KERNEL_MEMORY");
    char* puerto_km = config_get_string_value(config, "PUERTO_KERNEL_MEMORY");

    int fd_kernel_memory = crear_conexion(logger, ip_km, puerto_km);
    if (fd_kernel_memory == -1) {
        log_error(logger, "No se pudo conectar a Kernel Memory");
        free(memoria);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    if (enviar_handshake(fd_kernel_memory, MODULO_MEMORY_STICK, tamanio_str) == -1) {
        log_error(logger, "Error en handshake con Kernel Memory");
        liberar_conexion(fd_kernel_memory);
        free(memoria);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    log_info(logger, "## Conectado a Kernel Memory");

    // Iniciar servidor para CPUs
    char* puerto = config_get_string_value(config, "PUERTO_ESCUCHA");
    int server_fd = iniciar_servidor(logger, puerto);
    if (server_fd == -1) {
        log_error(logger, "No se pudo iniciar el servidor");
        liberar_conexion(fd_kernel_memory);
        free(memoria);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    log_info(logger, "Memory Stick lista - Escuchando en puerto %s", puerto);

    // Loop de aceptación de conexiones (multihilo)
    while (1) {
        int client_fd = esperar_cliente(logger, server_fd);
        if (client_fd == -1) continue;

        int* fd_ptr = malloc(sizeof(int));
        *fd_ptr = client_fd;

        pthread_t thread;
        pthread_create(&thread, NULL, atender_cliente, fd_ptr);
        pthread_detach(thread);
    }

    free(memoria);
    config_destroy(config);
    log_destroy(logger);
    return EXIT_SUCCESS;
}
