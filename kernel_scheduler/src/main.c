#include <stdlib.h>
#include <IoManager.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <semaphore.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <planificador_largo_plazo.h>
#include <planificador_corto_plazo.h>
#include <utils/utils.h>
#include <errno.h>
#include <stdbool.h>

t_log* logger;
int fd_kernel_memory;
int cpu_socket_global = -1;
int quantum_global = 0;
bool desalojo_entre_colas = false;
int colas_cmn = 1;
t_pcb* pcb_en_ejecucion = NULL;
uint32_t next_pid = 1;
extern t_list* cola_ready;
extern pthread_mutex_t mutex_ready;
extern sem_t sem_ready;
sem_t sem_cpu_libre;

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
            cpu_socket_global = client_fd;

            // Mandar PID 0 a la CPU para que empiece a ejecutar

            // Verificar si es necesario, ya se realiza con el planificador(LUCAS)
           /*  t_paquete* paquete_pid = crear_paquete(EJECUTAR_PROCESO);
            agregar_int_a_paquete(paquete_pid, 0);  // PID = 0
            enviar_paquete(paquete_pid, client_fd);
            eliminar_paquete(paquete_pid);
            log_info(logger, "## PID: 0 enviado a CPU %s", identificador); */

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
                    desp += tam_motivo;

                    char syscall_nombre[64] = {0};
                    char syscall_param[256] = {0};
                    if (motivo == SYSCALL_REQUEST_CODE) {
                        if (desp + (int)sizeof(int) <= tamanio_buffer) {
                            int tam_sc = 0;
                            memcpy(&tam_sc, buffer + desp, sizeof(int));
                            desp += sizeof(int);
                            if (tam_sc > 0 && tam_sc < 64 && desp + tam_sc <= tamanio_buffer) {
                                memcpy(syscall_nombre, buffer + desp, tam_sc);
                                desp += tam_sc;
                            }
                        }
                        if (desp + (int)sizeof(int) <= tamanio_buffer) {
                            int tam_p = 0;
                            memcpy(&tam_p, buffer + desp, sizeof(int));
                            desp += sizeof(int);
                            if (tam_p > 0 && tam_p < 256 && desp + tam_p <= tamanio_buffer) {
                                memcpy(syscall_param, buffer + desp, tam_p);
                            }
                        }
                    }

                    free(buffer);

                    if (motivo == EXIT) {
                        log_info(logger, "## (%u) finalizó su ejecución con motivo de EXIT", pid);
                        pcb_destruir(pcb_en_ejecucion);
                        pcb_en_ejecucion = NULL;
                        sem_post(&sem_cpu_libre);
                    }
                    else if (motivo == INTERRUPCION || motivo == MOTIVO_FIN_QUANTUM) {
                        encolar_ready(pcb_en_ejecucion);
                        pcb_en_ejecucion = NULL;
                        sem_post(&sem_cpu_libre);
                    }
                    else if (motivo == SYSCALL_REQUEST_CODE) {
                        log_info(logger, "## (%u) - Solicitó syscall: %s", pid, syscall_nombre);
                        if (strcmp(syscall_nombre, "INIT_PROC") == 0) {
                            crear_proceso_nuevo(syscall_param, next_pid++, 0);
                        }
                        encolar_ready(pcb_en_ejecucion);
                        pcb_en_ejecucion = NULL;
                        sem_post(&sem_cpu_libre);
                    }
                    else {
                        log_warning(logger, "## (%u) Motivo de devolución desconocido: %d", pid, motivo);
                        encolar_ready(pcb_en_ejecucion);
                        pcb_en_ejecucion = NULL;
                        sem_post(&sem_cpu_libre);
                    }
                }
            }
            break;
        }
        case MODULO_IO: {
            log_info(logger, "## IO %s Conectado", identificador);
            
            interaccion_Io(logger, identificador, client_fd);
            break;
        }
        default:
            log_warning(logger, "Módulo inesperado: %s", nombre_modulo(tipo));
            break;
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
    char* algoritmo_planificador = config_get_string_value(config, "PLANIFICATION_ALGORITHM");
    quantum_global = config_get_int_value(config, "RR_QUANTUM");

    char* queues_alg_raw = config_get_string_value(config, "QUEUES_ALGORITHMS");
    if (queues_alg_raw != NULL) {
        colas_cmn = 1;
        for (const char* p = queues_alg_raw; *p; p++)
            if (*p == ',') colas_cmn++;
    }
    char* preemption_str = config_get_string_value(config, "QUEUE_PREEMPTION");
    desalojo_entre_colas = (preemption_str != NULL && strcmp(preemption_str, "TRUE") == 0);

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

    sem_init(&sem_cpu_libre, 0, 1);
    iniciar_planificacion_largo_plazo();
    iniciar_planificacion_corto_plazo(algoritmo_planificador);

    // Crear proceso inicial con PID 0 y máxima prioridad
    uint32_t prioridad_inicial = (colas_cmn > 0) ? (uint32_t)(colas_cmn - 1) : 0;
    crear_proceso_nuevo(argv[2], 0, prioridad_inicial);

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