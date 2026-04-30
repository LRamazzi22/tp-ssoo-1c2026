#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include "ciclo_cpu.h"
#include "main.h"

t_log* logger;

int cpu_cliente_kernel_memory = -1;
int cpu_cliente_kernel_scheduler = -1;

int main(int argc, char* argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Identificador]\n", argv[0]);
        return EXIT_FAILURE;
    }

    char* id = argv[2];

    t_config* config = config_create(argv[1]);
    if (config == NULL) {
        fprintf(stderr, "Error al leer archivo de configuración: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    char log_file[64];
    snprintf(log_file, sizeof(log_file), "cpu_%s.log", id);

    logger = log_create(log_file, "CPU", true,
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

    if (enviar_handshake(fd_kernel_scheduler, MODULO_CPU, id) == -1) {
        log_error(logger, "Error en handshake con Kernel Scheduler");
        liberar_conexion(fd_kernel_scheduler);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }
    cpu_cliente_kernel_scheduler = fd_kernel_scheduler; 

    log_info(logger, "Conectado a Kernel Scheduler");

    // Conectar a Kernel Memory
    char* ip_km = config_get_string_value(config, "IP_KERNEL_MEMORY");
    char* puerto_km = config_get_string_value(config, "PUERTO_KERNEL_MEMORY");

    int fd_kernel_memory = crear_conexion(logger, ip_km, puerto_km);
    if (fd_kernel_memory == -1) {
        log_error(logger, "No se pudo conectar a Kernel Memory");
        liberar_conexion(fd_kernel_scheduler);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    if (enviar_handshake(fd_kernel_memory, MODULO_CPU, id) == -1) {
        log_error(logger, "Error en handshake con Kernel Memory");
        liberar_conexion(fd_kernel_scheduler);
        liberar_conexion(fd_kernel_memory);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    log_info(logger, "Conectado a Kernel Memory");

    // En futuros checkpoints: esperar PID del Kernel Scheduler y comenzar ciclo de instrucción
    // Las conexiones a Memory Sticks se establecerán cuando Kernel Memory notifique su existencia
    /* log_info(logger, "CPU %s lista, esperando instrucciones...", id);

    pause(); */

    cpu_cliente_kernel_memory = fd_kernel_memory;
    log_info(logger, "CPU %s lista, comenzando ciclo de instrucciones...", id);

    while (true) {
        int resultado = cpu_ejecutar_ciclo();
        if (resultado != 0) {
            log_info(logger, "CPU %s detiene el ciclo con codigo %d", id, resultado);
            break;
        }
    }

    liberar_conexion(fd_kernel_scheduler);
    liberar_conexion(fd_kernel_memory);
    config_destroy(config);
    log_destroy(logger);
    return EXIT_SUCCESS;
}
