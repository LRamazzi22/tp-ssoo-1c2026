#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>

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

    t_log* logger = log_create(log_file, "IO", true,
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

    // Esperar peticiones del Kernel Scheduler
    // En futuros checkpoints se procesarán STDIN/STDOUT/SLEEP
    log_info(logger, "IO %s lista, esperando peticiones...", tipo_io);

   
while (1) {
    t_paquete* paquete = recibir_paquete(fd_kernel_scheduler);
    if (paquete == NULL) {
        log_error(logger, "El Kernel se desconectó");
        break;
    }

    // Supongamos que el Kernel te manda un código de operación
    switch (paquete->codigo_operacion) {
        case OPERACION_IO:
            log_info(logger, "## PID: <PID> Inicio de IO"); // Log obligatorio [cite: 404]
            
            if (strcmp(tipo_io, "SLEEP") == 0) {
                int tiempo_ms = leer_tiempo(paquete);
                log_info(logger, "## PID: <PID> Haciendo sleep por %d milisegundos", tiempo_ms); 
                usleep(tiempo_ms * 1000); 
            } 
            else if (strcmp(tipo_io, "STDIN") == 0) {
                // Lógica de leer por teclado usando fgets() o similar 
            }
            else if (strcmp(tipo_io, "STDOUT") == 0) {
                // Lógica de imprimir el contenido recibido [cite: 398]
            }

            log_info(logger, "## PID: <PID> Fin de IO"); 
            enviar_confirmacion(fd_kernel_scheduler); 
            break;
            
        default:
            log_warning(logger, "Operación desconocida");
            break;
    }
    eliminar_paquete(paquete);
}

    liberar_conexion(fd_kernel_scheduler);
    config_destroy(config);
    log_destroy(logger);
    return EXIT_SUCCESS;
}
