#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <semaphore.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <utils/utils.h>

#include <IoManager.h>
#include <planificador_largo_plazo.h>
#include <planificador_corto_plazo.h>
#include <gestor_procesos.h>
#include <mutex_manager.h>
#include <syscall_handler.h>

t_log* logger;
int fd_kernel_memory;
int cpu_socket_global = -1;
pthread_mutex_t mutex_cpu_socket = PTHREAD_MUTEX_INITIALIZER;
int quantum_global = 0;
t_pcb* pcb_en_ejecucion = NULL;
pthread_mutex_t mutex_pcb_ejecucion = PTHREAD_MUTEX_INITIALIZER;
sem_t sem_cpu_libre;

extern t_list* cola_ready;
extern pthread_mutex_t mutex_ready;
extern pthread_cond_t cond_ready;

static void devolver_a_cola_ready(t_pcb* pcb) {
    pcb_cambiar_estado(pcb, READY);
    pthread_mutex_lock(&mutex_ready);
    list_add(cola_ready, pcb);
    pthread_mutex_unlock(&mutex_ready);
    pthread_cond_broadcast(&cond_ready);
}

static void finalizar_proceso_en_ejecucion(uint32_t pid, const char* motivo) {
    pthread_mutex_lock(&mutex_pcb_ejecucion);
    t_pcb* pcb = pcb_en_ejecucion;
    if (pcb == NULL || pcb->pid != pid) {
        pcb = buscar_pcb_por_pid(pid);
    }
    if (pcb == pcb_en_ejecucion) {
        pcb_en_ejecucion = NULL;
    }
    pthread_mutex_unlock(&mutex_pcb_ejecucion);

    if (pcb == NULL) {
        log_warning(logger, "Se pidió finalizar PID %u pero no hay PCB", pid);
        return;
    }

    // Si por algun motivo quedo encolado en otra estructura, lo sacamos
    pthread_mutex_lock(&mutex_ready);
    list_remove_element(cola_ready, pcb);
    pthread_mutex_unlock(&mutex_ready);

    mutex_manager_quitar_de_colas_de_espera(pcb);
    io_manager_quitar_de_colas_de_espera(pcb);
    mutex_manager_liberar_de_proceso(pcb);
    pcb_cambiar_estado(pcb, EXIT_PROCESS);
    log_info(logger, "## (%u) finalizó su ejecución con motivo de %s", pid, motivo);
    gestor_procesos_eliminar(pid);
    pcb_destruir(pcb);
}

static void procesar_devolver_proceso(int client_fd, const char* identificador) {
    t_list* campos = recibir_paquete(client_fd);
    if (campos == NULL || list_size(campos) < 2) {
        log_error(logger, "Devolución de proceso con campos insuficientes");
        if (campos) list_destroy_and_destroy_elements(campos, free);
        return;
    }

    uint32_t pid = *(uint32_t*)list_get(campos, 0);
    int motivo = *(int*)list_get(campos, 1);

    char* nombre_syscall = NULL;
    char* arg1 = NULL;
    char* arg2 = NULL;
    if (list_size(campos) >= 3) nombre_syscall = strdup((char*)list_get(campos, 2));
    if (list_size(campos) >= 4) arg1 = strdup((char*)list_get(campos, 3));
    if (list_size(campos) >= 5) arg2 = strdup((char*)list_get(campos, 4));

    list_destroy_and_destroy_elements(campos, free);

    log_debug(logger, "PID %u devuelto por CPU %s - Motivo: %d", pid, identificador, motivo);

    if (motivo == EXIT) {
        /* Notificar a KM para liberar segmentos */
        pthread_mutex_lock(&mutex_km_write);
        t_paquete* pkt_exit = crear_paquete(FINALIZAR_PROCESO_KM);
        agregar_a_paquete(pkt_exit, &pid, sizeof(uint32_t));
        enviar_paquete(pkt_exit, fd_kernel_memory);
        eliminar_paquete(pkt_exit);
        pthread_mutex_unlock(&mutex_km_write);

        finalizar_proceso_en_ejecucion(pid, "EXIT");
        sem_post(&sem_cpu_libre);
    } else if (motivo == MOTIVO_FIN_QUANTUM || motivo == INTERRUPCION) {
        log_info(logger, "## (%u) - Desalojado por fin de quantum", pid);
        pthread_mutex_lock(&mutex_pcb_ejecucion);
        t_pcb* pcb_actual = pcb_en_ejecucion;
        if (pcb_actual != NULL && pcb_actual->pid == pid) {
            pcb_en_ejecucion = NULL;
        } else {
            pcb_actual = NULL;
        }
        pthread_mutex_unlock(&mutex_pcb_ejecucion);
        if (pcb_actual != NULL) {
            devolver_a_cola_ready(pcb_actual);
        }
        sem_post(&sem_cpu_libre);
    } else if (motivo == SYSCALL_REQUEST_CODE) {
        t_resultado_syscall resultado = syscall_handler_procesar(pid, nombre_syscall, arg1, arg2);

        if (resultado == SYSCALL_RESULTADO_FINALIZAR) {
            finalizar_proceso_en_ejecucion(pid, nombre_syscall ? nombre_syscall : "EXIT");
            sem_post(&sem_cpu_libre);
        } else if (resultado == SYSCALL_RESULTADO_BLOQUEAR) {
            pthread_mutex_lock(&mutex_pcb_ejecucion);
            if (pcb_en_ejecucion != NULL && pcb_en_ejecucion->pid == pid) {
                pcb_en_ejecucion = NULL;
            }
            pthread_mutex_unlock(&mutex_pcb_ejecucion);
            sem_post(&sem_cpu_libre);
        } else {
            pthread_mutex_lock(&mutex_pcb_ejecucion);
            t_pcb* pcb_actual = pcb_en_ejecucion;
            if (pcb_actual != NULL && pcb_actual->pid == pid) {
                pcb_en_ejecucion = NULL;
            } else {
                pcb_actual = NULL;
            }
            pthread_mutex_unlock(&mutex_pcb_ejecucion);
            if (pcb_actual != NULL) {
                devolver_a_cola_ready(pcb_actual);
            }
            sem_post(&sem_cpu_libre);
        }
    } else if (motivo == SEG_FAULT) {
        pthread_mutex_lock(&mutex_km_write);
        t_paquete* pkt_exit = crear_paquete(FINALIZAR_PROCESO_KM);
        agregar_a_paquete(pkt_exit, &pid, sizeof(uint32_t));
        enviar_paquete(pkt_exit, fd_kernel_memory);
        eliminar_paquete(pkt_exit);
        pthread_mutex_unlock(&mutex_km_write);

        finalizar_proceso_en_ejecucion(pid, "SEG_FAULT");
        sem_post(&sem_cpu_libre);
    } else {
        log_warning(logger, "Motivo de devolución desconocido: %d (PID %u)", motivo, pid);
        sem_post(&sem_cpu_libre);
    }

    free(nombre_syscall);
    free(arg1);
    free(arg2);
}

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
            pthread_mutex_lock(&mutex_cpu_socket);
            cpu_socket_global = client_fd;
            pthread_mutex_unlock(&mutex_cpu_socket);

            while (1) {
                int cod_op = recibir_operacion(client_fd);
                if (cod_op == -1) {
                    log_info(logger, "CPU %s desconectada", identificador);
                    pthread_mutex_lock(&mutex_cpu_socket);
                    cpu_socket_global = -1;
                    pthread_mutex_unlock(&mutex_cpu_socket);
                    // Si quedo un proceso ejecutando, lo devolvemos a READY
                    pthread_mutex_lock(&mutex_pcb_ejecucion);
                    t_pcb* pcb_huerfano = pcb_en_ejecucion;
                    pcb_en_ejecucion = NULL;
                    pthread_mutex_unlock(&mutex_pcb_ejecucion);
                    if (pcb_huerfano != NULL) {
                        devolver_a_cola_ready(pcb_huerfano);
                        sem_post(&sem_cpu_libre);
                    }
                    break;
                }
                if (cod_op == DEVOLVER_PROCESO) {
                    procesar_devolver_proceso(client_fd, identificador);
                } else {
                    log_warning(logger, "Operación desconocida de CPU %s: %d", identificador, cod_op);
                }
            }
            break;
        }
        case MODULO_IO: {
            log_info(logger, "## IO %s Conectada", identificador);
            io_manager_registrar(identificador, client_fd);
            io_manager_atender_respuestas(identificador, client_fd);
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

    char* ip_km = config_get_string_value(config, "IP_KERNEL_MEMORY");
    char* puerto_km = config_get_string_value(config, "PUERTO_KERNEL_MEMORY");
    char* algoritmo_planificador = config_get_string_value(config, "PLANIFICATION_ALGORITHM");
    quantum_global = config_get_int_value(config, "RR_QUANTUM");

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

    gestor_procesos_inicializar();
    mutex_manager_inicializar();
    io_manager_inicializar();

    iniciar_planificacion_largo_plazo();
    iniciar_planificacion_corto_plazo(algoritmo_planificador);

    crear_proceso_inicial(argv[2]);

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
