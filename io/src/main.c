#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <utils/utils.h>
#include <sleep.h>
#include <stdout.h>
#include <stdin.h>

t_log* logger;

int main(int argc, char* argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Tipo]\n", argv[0]);
        return EXIT_FAILURE;
    }

    char* tipo_io = argv[2];


    t_config* config = config_create(argv[1]);
    if (config == NULL) {
        fprintf(stderr, "Error al leer archivo de configuración: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    char log_file[64];
    snprintf(log_file, sizeof(log_file), "io_%s.log", tipo_io);

    logger = log_create(log_file, "IO", true,
                                log_level_from_string(config_get_string_value(config, "LOG_LEVEL")));

    // Conectar a Kernel Scheduler
    char* ip_ks = config_get_string_value(config, "IP_KERNEL_SCHEDULER");
    char* puerto_ks = config_get_string_value(config, "PUERTO_KERNEL_SCHEDULER");

    int fd_kernel_scheduler = crear_conexion(logger, ip_ks, puerto_ks);
    if (fd_kernel_scheduler == -1) {
        log_error(logger, "No se pudo conectar a Kernel Scheduler");
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    if (enviar_handshake(fd_kernel_scheduler, MODULO_IO, tipo_io) == -1) {
        log_error(logger, "Error en handshake con Kernel Scheduler");
        liberar_conexion(fd_kernel_scheduler);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    log_info(logger, "## Conectado a Kernel Scheduler");

    if (strcmp(tipo_io, "STDIN") == 0) {
        iniciar_interfaz_stdin(fd_kernel_scheduler, logger, config);
    } else if (strcmp(tipo_io, "STDOUT") == 0) {
        iniciar_interfaz_stdout(fd_kernel_scheduler, logger, config);
    } else if (strcmp(tipo_io, "SLEEP") == 0) {
        iniciar_interfaz_sleep(fd_kernel_scheduler, logger, config);
    } else {
        log_error(logger, "Modo de IO no reconocido: %s", tipo_io);
    }

    // Esperar peticiones del Kernel Scheduler
    // En futuros checkpoints se procesarán STDIN/STDOUT/SLEEP
    log_info(logger, "IO %s lista, esperando peticiones...", tipo_io);

   
    pause();


    liberar_conexion(fd_kernel_scheduler);
    config_destroy(config);
    log_destroy(logger);
    return EXIT_SUCCESS;
}
