#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <utils/utils.h>
#include <errno.h>

t_log* logger;
int fd_kernel_memory;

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
        case MODULO_CPU: {
            log_info(logger, "## CPU %s Conectada", identificador);

            // Mandar PID 0 a la CPU para que empiece a ejecutar
            t_paquete* paquete_pid = crear_paquete(EJECUTAR_PROCESO);
            agregar_int_a_paquete(paquete_pid, 0);  // PID = 0
            enviar_paquete(paquete_pid, client_fd);
            eliminar_paquete(paquete_pid);
            log_info(logger, "## PID: 0 enviado a CPU %s", identificador);

            // Esperar que la CPU devuelva el proceso cuando termina
            while (1) {
                int cod_op = recibir_operacion(client_fd);
                if (cod_op == -1) {
                    log_info(logger, "CPU %s desconectada", identificador);
                    break;
                }
                if (cod_op == DEVOLVER_PROCESO) {
                    int tamanio_buffer = 0;
                    void* buffer = recibir_buffer(&tamanio_buffer, client_fd);
                    if (buffer == NULL) break;

                    int desp = 0;

                    int tam_pid = 0;
                    memcpy(&tam_pid, buffer + desp, sizeof(int));
                    desp += sizeof(int);
                    uint32_t pid = 0;
                    memcpy(&pid, buffer + desp, tam_pid);
                    desp += tam_pid;

                    int tam_motivo = 0;
                    memcpy(&tam_motivo, buffer + desp, sizeof(int));
                    desp += sizeof(int);
                    int motivo = 0;
                    memcpy(&motivo, buffer + desp, tam_motivo);

                    free(buffer);

                    log_info(logger, "## PID: %u devuelto por CPU %s - Motivo: %d", pid, identificador, motivo);

                    // Por ahora: si es EXIT_PROC, logueamos fin del proceso
                    if (motivo == EXIT_PROC) {
                        log_info(logger, "## (%u) finalizó su ejecución con motivo de EXIT", pid);
                    }
                }
            }
            break;
        }

        case MODULO_IO: {
            log_info(logger, "## IO %s Conectado", identificador);
            
            if (strcmp(identificador, "SLEEP") == 0) {
                log_info(logger, "Mandando petición de prueba a SLEEP...");
                
                t_paquete* peticion_sleep = crear_paquete(OPERACION_IO); 
                
                // Agregamos PID 0 y 5000 milisegundos (5 segundos)
                agregar_int_a_paquete(peticion_sleep, 0);
                agregar_int_a_paquete(peticion_sleep, 5000);
                
                enviar_paquete(peticion_sleep, client_fd);
                eliminar_paquete(peticion_sleep);
                
                
                int cod_op = recibir_operacion(client_fd);
                if (cod_op == IO_FINALIZADA) { 
                    log_info(logger, "¡El módulo SLEEP terminó su tarea y avisó al Kernel!");
                } else if (cod_op == -1) {
                    log_error(logger, "El módulo SLEEP se desconectó inesperadamente.");
                }
            } if(strcmp(identificador, "STDOUT") == 0)
            {
                log_info(logger, "Mandando petición de prueba a STDOUT...");
                
                t_paquete* peticion_stdout = crear_paquete(OPERACION_IO); 
                
                char* mensaje_prueba = "Hola Mundo desde el Kernel Scheduler!";
                
                // 3. Calculamos el tamaño: strlen(texto) + 1 (para incluir el \0)
                int tamanio_mensaje = strlen(mensaje_prueba) + 1;
                
                // 4. Lo agregamos al paquete
                
                agregar_int_a_paquete(peticion_stdout, 0); //PID
                agregar_a_paquete(peticion_stdout, mensaje_prueba, tamanio_mensaje);
                
                enviar_paquete(peticion_stdout, client_fd);
                eliminar_paquete(peticion_stdout);
                
                
                int cod_op = recibir_operacion(client_fd);
                if (cod_op == IO_FINALIZADA) { 
                    log_info(logger, "¡El módulo STDOUT terminó su tarea y avisó al Kernel!");
                } else if (cod_op == -1) {
                    log_error(logger, "El módulo STDOUT se desconectó inesperadamente.");
                }
            } 
            else {
                // Comportamiento por defecto para STDIN por ahora
                char buf2;
                while (recv(client_fd, &buf2, 1, 0) > 0);
            }
            break;

        default:
            log_warning(logger, "Módulo inesperado: %s", nombre_modulo(tipo));
            break;
        }
    }

    liberar_conexion(client_fd);
    return NULL;
}

int main(int argc, char* argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Path Proceso Inicial]\n", argv[0]);
        return EXIT_FAILURE;
    }

    t_config* config = config_create(argv[1]);
    if (config == NULL) {
        fprintf(stderr, "Error al leer archivo de configuración: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    logger = log_create("kernel_scheduler.log", "KERNEL_SCHEDULER", true,
                         log_level_from_string(config_get_string_value(config, "LOG_LEVEL")));

    // Conectar a Kernel Memory (debe estar iniciado antes)
    char* ip_km = config_get_string_value(config, "IP_KERNEL_MEMORY");
    char* puerto_km = config_get_string_value(config, "PUERTO_KERNEL_MEMORY");

    fd_kernel_memory = crear_conexion(logger, ip_km, puerto_km);
    if (fd_kernel_memory == -1) {
        log_error(logger, "No se pudo conectar a Kernel Memory");
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    if (enviar_handshake(fd_kernel_memory, MODULO_KERNEL_SCHEDULER, NULL) == -1) {
        log_error(logger, "Error en handshake con Kernel Memory");
        liberar_conexion(fd_kernel_memory);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    log_info(logger, "## Conectado a Kernel Memory");

    // Avisar a KM qué archivo ejecuta el PID 0
    char* path_proceso = argv[2];   // el segundo argumento del KS
    t_paquete* paquete_proceso = crear_paquete(REGISTRAR_PROCESO);
    agregar_int_a_paquete(paquete_proceso, 0);                          // PID = 0
    agregar_a_paquete(paquete_proceso, path_proceso, strlen(path_proceso) + 1);
    enviar_paquete(paquete_proceso, fd_kernel_memory);
    log_debug(logger, "REGISTRAR_PROCESO enviado - PID: 0 - Path: '%s'", path_proceso);
    eliminar_paquete(paquete_proceso);
    log_info(logger, "## Proceso inicial registrado: %s", path_proceso);

    // Iniciar servidor para CPUs e IO
    char* puerto = config_get_string_value(config, "PUERTO_ESCUCHA");
    int server_fd = iniciar_servidor(logger, puerto);
    if (server_fd == -1) {
        log_error(logger, "No se pudo iniciar el servidor");
        liberar_conexion(fd_kernel_memory);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    log_info(logger, "Kernel Scheduler listo - Escuchando en puerto %s", puerto);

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

    liberar_conexion(fd_kernel_memory);
    config_destroy(config);
    log_destroy(logger);
    return EXIT_SUCCESS;
}
