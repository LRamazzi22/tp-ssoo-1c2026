#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <utils/utils.h>
#include "ciclo_cpu.h"
#include "contexto.h"
#include "syscalls.h"
#include "conexiones.h"
#include "main.h"

t_log* logger;

int cpu_cliente_kernel_memory = -1;
int cpu_cliente_kernel_scheduler = -1;
uint32_t pid_en_ejecucion = 0;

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
    log_info(logger, "## Conectado a Kernel Scheduler");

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

    cpu_cliente_kernel_memory = fd_kernel_memory;
    log_info(logger, "## Conectado a Kernel Memory");

    // Pedir a Kernel Memory el mapa de Memory Sticks y conectarse directo a ellos
    if (cpu_conectar_sticks(id) != 0) {
        log_error(logger, "No se pudo conectar a los Memory Sticks");
        liberar_conexion(fd_kernel_scheduler);
        liberar_conexion(fd_kernel_memory);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    while (1) {
        int cod_op = recibir_operacion(cpu_cliente_kernel_scheduler);
        if (cod_op == -1) {
            log_info(logger, "Kernel Scheduler desconectado, cerrando CPU %s", id);
            break;
        }
        if (cod_op != EJECUTAR_PROCESO) {
            // Drenar el buffer del paquete para no dejar bytes sueltos en el socket
            int tam_descarte = 0;
            void* descarte = recibir_buffer(&tam_descarte, cpu_cliente_kernel_scheduler);
            free(descarte);
            log_debug(logger, "Descartando mensaje con cod_op %d (interrupción tardía)", cod_op);
            continue;
        }

        int tamanio_buffer = 0;
        void* buffer_pid = recibir_buffer(&tamanio_buffer, cpu_cliente_kernel_scheduler);
        if (buffer_pid == NULL) {
            log_error(logger, "Error al recibir PID del KS");
            break;
        }

        int desplazamiento = 0;
        int tam_pid = 0;
        memcpy(&tam_pid, buffer_pid, sizeof(int));
        desplazamiento += sizeof(int);
        memcpy(&pid_en_ejecucion, buffer_pid + desplazamiento, tam_pid);
        free(buffer_pid);

        log_info(logger, "CPU %s recibió PID %u", id, pid_en_ejecucion);

        pedir_contexto_a_km();

        while (1) {
            int resultado = cpu_ejecutar_ciclo();

            if (resultado == RESULTADO_KS_CAIDO) {
                log_info(logger, "Kernel Scheduler desconectado durante la ejecución de PID %u", pid_en_ejecucion);
                break;
            }

            if (resultado == RESULTADO_SYSCALL) {
                break;
            }

            if (resultado == RESULTADO_INT_QUANTUM) {
                devolver_proceso_al_ks((int)MOTIVO_FIN_QUANTUM, NULL, NULL, NULL);
                break;
            }

            if (resultado == RESULTADO_INT) {
                devolver_proceso_al_ks((int)INTERRUPCION, NULL, NULL, NULL);
                break;
            }

            if (resultado < 0) {
                devolver_proceso_al_ks((int)EXIT, NULL, NULL, NULL);
                break;
            }
        }
    }

    liberar_conexion(fd_kernel_scheduler);
    liberar_conexion(fd_kernel_memory);
    config_destroy(config);
    log_destroy(logger);
    return EXIT_SUCCESS;
}
