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
    log_info(logger, "## Conectado a Kernel Scheduler");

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

    cpu_cliente_kernel_memory = fd_kernel_memory;
    log_info(logger, "## Conectado a Kernel Memory");

    while (1) {
        log_info(logger, "CPU %s esperando PID del Kernel Scheduler...", id);

        int cod_op = recibir_operacion(cpu_cliente_kernel_scheduler);
        if (cod_op == -1) {
            log_info(logger, "KS desconectado, cerrando CPU %s", id);
            break;
        }
        if (cod_op != EJECUTAR_PROCESO) {
            log_warning(logger, "Se esperaba EJECUTAR_PROCESO pero llegó: %d", cod_op);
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

        log_info(logger, "CPU %s - PID recibido: %u - Comenzando ciclo...", id, pid_en_ejecucion);

        // Ciclo de instrucción para este proceso
        while (1) {
            int resultado = cpu_ejecutar_ciclo();

            if (resultado == RESULTADO_SYSCALL) {
                // devolver_proceso_al_ks ya fue llamado dentro de ejecutar_instruccion
                // No enviar nada más acá
                log_info(logger, "CPU %s - Syscall procesada", id);
                break;
            }

            if (resultado == RESULTADO_INT) {
                log_info(logger, "## Interrupción recibida");
                // Este es el único caso donde main.c envía DEVOLVER_PROCESO
                // porque check_interrupt no llama a devolver_proceso_al_ks
                t_paquete* pkt = crear_paquete(DEVOLVER_PROCESO);
                agregar_int_a_paquete(pkt, (int)pid_en_ejecucion);
                agregar_int_a_paquete(pkt, (int)INTERRUPCION);
                enviar_paquete(pkt, cpu_cliente_kernel_scheduler);
                eliminar_paquete(pkt);
                break;
            }

            if (resultado < 0) {
                log_error(logger, "CPU %s - Error en ciclo, código %d", id, resultado);
                // Enviar EXIT al KS para que no quede colgado esperando
                t_paquete* pkt = crear_paquete(DEVOLVER_PROCESO);
                agregar_int_a_paquete(pkt, (int)pid_en_ejecucion);
                agregar_int_a_paquete(pkt, (int)EXIT);
                enviar_paquete(pkt, cpu_cliente_kernel_scheduler);
                eliminar_paquete(pkt);
                break;
            }
        }
        // Volvemos al inicio del while(1) externo a esperar el próximo PID
    }
    

    liberar_conexion(fd_kernel_scheduler);
    liberar_conexion(fd_kernel_memory);
    config_destroy(config);
    log_destroy(logger);
    return EXIT_SUCCESS;
}
