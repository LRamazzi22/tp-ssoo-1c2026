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
#include <planificador_mediano_plazo.h>
#include <syscall_handler.h>
#include <gestor_procesos.h>
#include <gestor_cpus.h>
#include <utils/utils.h>
#include <errno.h>
#include <stdbool.h>

t_log* logger;
int fd_kernel_memory;
int quantum_global = 0;
bool desalojo_entre_colas = false;
int colas_cmn = 1;
pthread_mutex_t mutex_km_write = PTHREAD_MUTEX_INITIALIZER;
extern t_list* cola_ready;
extern pthread_mutex_t mutex_ready;
extern sem_t sem_ready;
sem_t sem_cpu_libre;

/* Pausa la planificación de corto plazo mientras se compacta la memoria.
   compactando indica que las interrupciones que devuelven las CPUs son por
   compactación (los Procesos van al frente de READY). */
pthread_mutex_t mutex_planificacion = PTHREAD_MUTEX_INITIALIZER;
volatile bool compactando = false;

static void parsear_syscall_buffer(void* buffer, int tamanio_buffer,
                                   uint32_t* pid, int* motivo,
                                   char** nombre, char** arg1, char** arg2) {
    int desp = 0;

    int tam_pid = 0;
    memcpy(&tam_pid, buffer + desp, sizeof(int)); desp += sizeof(int);
    memcpy(pid, buffer + desp, tam_pid); desp += tam_pid;

    int tam_motivo = 0;
    memcpy(&tam_motivo, buffer + desp, sizeof(int)); desp += sizeof(int);
    memcpy(motivo, buffer + desp, tam_motivo); desp += tam_motivo;

    *nombre = NULL;
    *arg1 = NULL;
    *arg2 = NULL;

    if (desp < tamanio_buffer) {
        int tam = 0;
        memcpy(&tam, buffer + desp, sizeof(int)); desp += sizeof(int);
        *nombre = malloc(tam + 1);
        memcpy(*nombre, buffer + desp, tam); (*nombre)[tam] = '\0';
        desp += tam;
    }
    if (desp < tamanio_buffer) {
        int tam = 0;
        memcpy(&tam, buffer + desp, sizeof(int)); desp += sizeof(int);
        *arg1 = malloc(tam + 1);
        memcpy(*arg1, buffer + desp, tam); (*arg1)[tam] = '\0';
        desp += tam;
    }
    if (desp < tamanio_buffer) {
        int tam = 0;
        memcpy(&tam, buffer + desp, sizeof(int)); desp += sizeof(int);
        *arg2 = malloc(tam + 1);
        memcpy(*arg2, buffer + desp, tam); (*arg2)[tam] = '\0';
        desp += tam;
    }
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
            t_cpu* cpu = gestor_cpus_registrar(client_fd, identificador);

            while (1) {
                int cod_op = recibir_operacion(client_fd);
                if (cod_op == -1) {
                    log_info(logger, "CPU %s desconectada", identificador);
                    /* Si estaba ejecutando un Proceso, lo devolvemos a READY. */
                    t_pcb* huerfano = gestor_cpus_eliminar(client_fd);
                    if (huerfano != NULL) {
                        log_warning(logger, "CPU %s se desconectó ejecutando PID %u, se reencola",
                                    identificador, huerfano->pid);
                        encolar_ready(huerfano);
                    }
                    break;
                }
                if (cod_op == DEVOLVER_PROCESO) {
                    int tamanio_buffer = 0;
                    void* buffer = recibir_buffer(&tamanio_buffer, client_fd);
                    if (buffer == NULL) {
                        t_pcb* huerfano = gestor_cpus_eliminar(client_fd);
                        if (huerfano != NULL) encolar_ready(huerfano);
                        break;
                    }

                    uint32_t pid = 0;
                    int motivo = 0;
                    char* nombre = NULL;
                    char* arg1_str = NULL;
                    char* arg2_str = NULL;

                    parsear_syscall_buffer(buffer, tamanio_buffer,
                                           &pid, &motivo, &nombre, &arg1_str, &arg2_str);
                    free(buffer);

                    /* Proceso que esta CPU tenía en ejecución. */
                    t_pcb* pcb_ejec = cpu->pcb_ejecutando;

                    gestor_cpus_marcar_devuelto(cpu);

                    log_debug(logger, "## PID: %u devuelto por CPU %s - Motivo: %d", pid, identificador, motivo);

                    if (motivo == EXIT) {
                        t_resultado_syscall res = syscall_handler_procesar(pid, "EXIT", NULL, NULL);
                        (void)res;
                        log_info(logger, "## (%u) finalizó su ejecución con motivo de EXIT", pid);
                        mediano_plazo_lock_estados();
                        gestor_procesos_eliminar(pid);
                        pcb_destruir(pcb_ejec);
                        mediano_plazo_unlock_estados();
                        gestor_cpus_liberar(cpu);
                    }
                    else if (motivo == SEG_FAULT) {
                        log_info(logger, "## (%u) finalizó su ejecución con motivo de SEG_FAULT", pid);
                        // Notificar a KM para liberar segmentos
                        pthread_mutex_lock(&mutex_km_write);
                        t_paquete* pkt = crear_paquete(FINALIZAR_PROCESO_KM);
                        agregar_a_paquete(pkt, &pid, sizeof(uint32_t));
                        enviar_paquete(pkt, fd_kernel_memory);
                        eliminar_paquete(pkt);
                        pthread_mutex_unlock(&mutex_km_write);

                        mediano_plazo_lock_estados();
                        gestor_procesos_eliminar(pid);
                        pcb_destruir(pcb_ejec);
                        mediano_plazo_unlock_estados();
                        gestor_cpus_liberar(cpu);

                        /* Se liberaron sus segmentos: intentar des-suspender. */
                        mediano_plazo_notificar_memoria_disponible();
                    }
                    else if (motivo == MOTIVO_FIN_QUANTUM) {
                        log_info(logger, "## (%u) - Desalojado por fin de quantum", pid);
                        encolar_ready(pcb_ejec);
                        gestor_cpus_liberar(cpu);
                    }
                    else if (motivo == INTERRUPCION) {
                        /* Puede ser desalojo por prioridad o por compactación.
                           Durante una compactación los desalojados van al frente. */
                        if (compactando) {
                            log_info(logger, "## (%u) - Desalojado por compactación", pid);
                            encolar_ready_al_frente(pcb_ejec);
                        } else {
                            log_info(logger, "## (%u) - Desalojado por interrupción", pid);
                            encolar_ready(pcb_ejec);
                        }
                        gestor_cpus_liberar(cpu);
                    }
                    else if (motivo == SYSCALL_REQUEST_CODE) {
                        t_resultado_syscall res = syscall_handler_procesar(pid, nombre, arg1_str, arg2_str);

                        switch (res) {
                            case SYSCALL_RESULTADO_CONTINUAR:
                                // El proceso sigue ejecutando, vuelve a READY
                                encolar_ready(pcb_ejec);
                                gestor_cpus_liberar(cpu);
                                break;
                            case SYSCALL_RESULTADO_VOLVER_A_CPU:
                                if (!despachar_en_cpu(cpu, pcb_ejec)) {
                                    log_warning(logger, "## (%u) La CPU %s ya no está disponible, vuelve a READY",
                                                pid, identificador);
                                    encolar_ready(pcb_ejec);
                                    gestor_cpus_liberar(cpu);
                                }
                                break;
                            case SYSCALL_RESULTADO_BLOQUEAR:
                                // El proceso fue bloqueado por la syscall
                                gestor_cpus_liberar(cpu);
                                break;
                            case SYSCALL_RESULTADO_FINALIZAR:
                                log_info(logger, "## (%u) finalizó su ejecución con motivo de EXIT", pid);
                                mediano_plazo_lock_estados();
                                gestor_procesos_eliminar(pid);
                                pcb_destruir(pcb_ejec);
                                mediano_plazo_unlock_estados();
                                gestor_cpus_liberar(cpu);
                                break;
                        }
                    }
                    else {
                        log_warning(logger, "## (%u) Motivo de devolución desconocido: %d", pid, motivo);
                        gestor_cpus_liberar(cpu);
                    }

                    free(nombre);
                    free(arg1_str);
                    free(arg2_str);
                }
            }
            break;
        }
        case MODULO_IO: {
            log_info(logger, "## IO %s Conectado", identificador);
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

    char* queues_alg_raw = config_get_string_value(config, "QUEUES_ALGORITHMS");
    if (queues_alg_raw != NULL) {
        colas_cmn = 1;
        for (const char* p = queues_alg_raw; *p; p++)
            if (*p == ',') colas_cmn++;
        parsear_queues_algorithms(queues_alg_raw);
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

    int suspension_timeout = config_get_int_value(config, "SUSPENSION_TIMEOUT");

    sem_init(&sem_cpu_libre, 0, 0);   // arranca en 0: cada CPU que conecta suma un turno
    gestor_cpus_inicializar();
    iniciar_planificacion_largo_plazo();
    iniciar_planificacion_corto_plazo(algoritmo_planificador);
    iniciar_planificacion_mediano_plazo(suspension_timeout);

    // Crear proceso inicial (PID 0, prioridad 0)
    crear_proceso_nuevo(argv[2], 0);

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
