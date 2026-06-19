#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>

#include <commons/collections/list.h>
#include <commons/log.h>
#include <IoManager.h>

#include <planificador_largo_plazo.h>

#include <gestor_procesos.h>
#include <utils/utils.h>

extern t_log* logger;
extern int fd_kernel_memory;

static t_list* cola_new;
t_list* cola_ready;

static pthread_mutex_t mutex_new  = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_ready       = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t  cond_ready        = PTHREAD_COND_INITIALIZER;
static pthread_cond_t cond_new    = PTHREAD_COND_INITIALIZER;

pthread_mutex_t mutex_km_write    = PTHREAD_MUTEX_INITIALIZER;

static pthread_mutex_t mutex_bsod = PTHREAD_MUTEX_INITIALIZER;
static bool bsod_flag = false;

/* Acceso a CPU: declaradas en main.c */
extern int cpu_socket_global;
extern pthread_mutex_t mutex_cpu_socket;
extern t_pcb* pcb_en_ejecucion;
extern pthread_mutex_t mutex_pcb_ejecucion;
extern pthread_mutex_t mutex_ready;

static void mover_a_ready(t_pcb* pcb) {
    pcb_cambiar_estado(pcb, READY);
    pthread_mutex_lock(&mutex_ready);
    list_add(cola_ready, pcb);
    pthread_mutex_unlock(&mutex_ready);
    pthread_cond_broadcast(&cond_ready);
}
static void registrar_proceso_en_kernel_memory(uint32_t pid, const char* path) {
    pthread_mutex_lock(&mutex_km_write);
    t_paquete* paquete = crear_paquete(REGISTRAR_PROCESO);
    agregar_int_a_paquete(paquete, (int)pid);
    agregar_a_paquete(paquete, (void*)path, strlen(path) + 1);
    enviar_paquete(paquete, fd_kernel_memory);
    eliminar_paquete(paquete);
    pthread_mutex_unlock(&mutex_km_write);
    log_debug(logger, "REGISTRAR_PROCESO -> KM - PID: %u - Path: %s", pid, path);
}

void iniciar_planificacion_largo_plazo(void) {
    cola_new   = list_create();
    cola_ready = list_create();

    pthread_t hilo_new;
    pthread_create(&hilo_new, NULL, planificador_new_to_ready, NULL);
    pthread_detach(hilo_new);

    pthread_t hilo_km;
    pthread_create(&hilo_km, NULL, planificador_kernel_memory_listener, NULL);
    pthread_detach(hilo_km);
}

void* planificador_new_to_ready(void* _unused) {
    (void)_unused;
    while (1) {
        pthread_mutex_lock(&mutex_bsod);
        bool bsod = bsod_flag;
        pthread_mutex_unlock(&mutex_bsod);
        if (bsod) break;

        pthread_mutex_lock(&mutex_new);
        while (list_is_empty(cola_new)) {
            pthread_cond_wait(&cond_new, &mutex_new);
            pthread_mutex_lock(&mutex_bsod);
            bool b = bsod_flag;
            pthread_mutex_unlock(&mutex_bsod);
            if (b) { pthread_mutex_unlock(&mutex_new); return NULL; }
        }
        t_pcb* pcb = list_remove(cola_new, 0);
        pthread_mutex_unlock(&mutex_new);

        if (!pcb) continue;
        pcb_cambiar_estado(pcb, READY);
        pthread_mutex_lock(&mutex_ready);
        list_add(cola_ready, pcb);
        pthread_mutex_unlock(&mutex_ready);
        pthread_cond_broadcast(&cond_ready);
    }
    return NULL;
}

static void finalizar_proceso(t_pcb* pcb, const char* motivo) {
    if (!pcb) return;
    log_info(logger, "## (%u) finalizó su ejecución con motivo de %s", pcb->pid, motivo);
    gestor_procesos_eliminar(pcb->pid);
    pcb_destruir(pcb);
}

static void finalizar_todos_los_procesos(void) {
    log_error(logger, "BSOD: finalizando todos los procesos por corrupción de memoria");
    pthread_mutex_lock(&mutex_new);
    while (!list_is_empty(cola_new)) finalizar_proceso(list_remove(cola_new, 0), "CORRUPCION_MEMORIA");
    pthread_mutex_unlock(&mutex_new);
    pthread_mutex_lock(&mutex_ready);
    while (!list_is_empty(cola_ready)) finalizar_proceso(list_remove(cola_ready, 0), "CORRUPCION_MEMORIA");
    pthread_mutex_unlock(&mutex_ready);
}

void* planificador_kernel_memory_listener(void* _unused) {
    (void)_unused;

    while (1) {
        pthread_mutex_lock(&mutex_bsod);
        bool bsod = bsod_flag;
        pthread_mutex_unlock(&mutex_bsod);
        if (bsod) break;

        int cod = recibir_operacion(fd_kernel_memory);

        if (cod == -1) {
            log_warning(logger, "KM listener: conexión cerrada, esperando reconexión");
            sleep(1);
            continue;
        }

        switch (cod) {

        case NUEVA_MEMORIA_DISPONIBLE: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, fd_kernel_memory);
            int bytes = buf ? *(int*)((char*)buf + sizeof(int)) : 0;
            free(buf);
            log_info(logger, "## Nueva Memory Stick conectada (%d bytes disponibles)", bytes);
            break;
        }
        
        case RESPUESTA_LECTURA_MEMORIA: {
            

            t_list* paquete = recibir_paquete(fd_kernel_memory);
            if (paquete == NULL) {
                log_error(logger, "[ERROR] El paquete recibido es NULL");
                break;
            }

            int size_paquete = list_size(paquete);
            

            if (size_paquete < 2) {
                log_error(logger, "[ERROR] Faltan datos en el paquete");
                list_destroy_and_destroy_elements(paquete, free);
                break;
            }

            uint32_t pid_devuelto = *(uint32_t*)list_get(paquete, 0);
            

            char* texto_leido_raw = (char*)list_get(paquete, 1);
            if (texto_leido_raw == NULL) {
                log_error(logger, "[ERROR] El string crudo es NULL");
                list_destroy_and_destroy_elements(paquete, free);
                break;
            }

            char* texto_leido = strdup(texto_leido_raw);
            

            list_destroy_and_destroy_elements(paquete, free);

            t_pcb* pcb = buscar_pcb_por_pid(pid_devuelto);
            if (pcb != NULL) {
                io_manager_encolar_bloqueado("STDOUT", pcb, 0, 0, texto_leido);
            } else {
                log_error(logger, "[ERROR] PCB no encontrado para el PID %u", pid_devuelto);
            }

            free(texto_leido);
            break;
        }

     case IO_FINALIZADA:
        case ESCRITURA_OK: {
          
            t_list* paquete = recibir_paquete(fd_kernel_memory);
            
            if (paquete == NULL || list_is_empty(paquete)) {
                log_error(logger, "[ERROR CRÍTICO] El paquete vino vacío. Imposible leer PID.");
                if (paquete) list_destroy_and_destroy_elements(paquete, free);
                break; 
            }

            uint32_t pid_devuelto = *(uint32_t*)list_get(paquete, 0);
            list_destroy_and_destroy_elements(paquete, free);

            
            
            t_pcb* pcb = buscar_pcb_por_pid(pid_devuelto);
            if (pcb != NULL) {
                log_info(logger, "## (%u) Escritura en memoria finalizada, pasa a READY", pid_devuelto);
                mover_a_ready(pcb);
            } else {
                log_error(logger, "[ERROR] No se pudo despertar al PID %u (No encontrado)", pid_devuelto);
            }
            break;
        }
        case MEMORIA_CORRUPTA: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, fd_kernel_memory);
            free(buf);

            pthread_mutex_lock(&mutex_bsod);
            bsod_flag = true;
            pthread_mutex_unlock(&mutex_bsod);

            pthread_cond_broadcast(&cond_new);
            pthread_cond_broadcast(&cond_ready);

            log_error(logger, "Kernel Memory notificó corrupción de memoria (BSOD)");
            finalizar_todos_los_procesos();
            log_error(logger, "Kernel Scheduler finaliza por BSOD");
            close(fd_kernel_memory);
            _exit(EXIT_FAILURE);
        }

        case SOLICITAR_COMPACTACION: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, fd_kernel_memory);
            free(buf);

            log_info(logger, "## KM solicita compactación - desalojando CPU");

            /* Interrumpir la CPU si hay un proceso en ejecución */
            pthread_mutex_lock(&mutex_pcb_ejecucion);
            t_pcb* pcb_actual = pcb_en_ejecucion;
            pthread_mutex_unlock(&mutex_pcb_ejecucion);

            if (pcb_actual) {
                pthread_mutex_lock(&mutex_cpu_socket);
                int socket_cpu = cpu_socket_global;
                pthread_mutex_unlock(&mutex_cpu_socket);

                if (socket_cpu >= 0) {
                    t_paquete* pkt = crear_paquete(INTERRUPCION_QUANTUM);
                    agregar_int_a_paquete(pkt, (int)pcb_actual->pid);
                    enviar_paquete(pkt, socket_cpu);
                    eliminar_paquete(pkt);
                }
            }

            /* Esperar hasta que no haya proceso en ejecución (max 5s) */
            for (int i = 0; i < 500; i++) {
                pthread_mutex_lock(&mutex_pcb_ejecucion);
                bool corriendo = (pcb_en_ejecucion != NULL);
                pthread_mutex_unlock(&mutex_pcb_ejecucion);
                if (!corriendo) break;
                usleep(10000);
            }

            /* Confirmar desalojo a KM */
            pthread_mutex_lock(&mutex_km_write);
            t_paquete* conf = crear_paquete(CONFIRMAR_DESALOJO);
            enviar_paquete(conf, fd_kernel_memory);
            eliminar_paquete(conf);
            pthread_mutex_unlock(&mutex_km_write);

            log_info(logger, "## Desalojo confirmado a KM");
            break;
        }

        case FIN_COMPACTACION: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, fd_kernel_memory);
            free(buf);
            log_info(logger, "## KM finalizó la compactación");
            break;
        }

        case RESULTADO_CREAR_SEGMENTO: {
            t_list* campos = recibir_paquete(fd_kernel_memory);
            if (!campos || list_size(campos) < 2) {
                if (campos) list_destroy_and_destroy_elements(campos, free);
                break;
            }
            uint32_t pid    = *(uint32_t*)list_get(campos, 0);
            int resultado   = *(int*)     list_get(campos, 1);
            list_destroy_and_destroy_elements(campos, free);

            t_pcb* pcb = buscar_pcb_por_pid(pid);
            if (!pcb) {
                log_error(logger, "RESULTADO_CREAR_SEGMENTO: PID %u no encontrado", pid);
                break;
            }

            if (resultado == 1) {
                log_info(logger, "## (%u) MEM_ALLOC exitoso - volviendo a READY", pid);
                pcb_cambiar_estado(pcb, READY);
                pthread_mutex_lock(&mutex_ready);
                list_add(cola_ready, pcb);
                pthread_mutex_unlock(&mutex_ready);
                pthread_cond_broadcast(&cond_ready);
            } else {
                log_error(logger, "## (%u) MEM_ALLOC falló - sin memoria", pid);
                gestor_procesos_eliminar(pid);
                pcb_destruir(pcb);
            }
            break;
        }

        default:
            log_warning(logger, "KM listener: operación inesperada %d", cod);
            break;
        }
    }
    return NULL;
}

void crear_proceso_nuevo(char* path_instrucciones, uint32_t prioridad) {
    uint32_t pid = gestor_procesos_proximo_pid();
    t_pcb* pcb   = pcb_crear(pid, prioridad);

    log_info(logger, "## (%u) Se crea el proceso - Estado: NEW", pid);

    gestor_procesos_registrar(pcb);
    registrar_proceso_en_kernel_memory(pid, path_instrucciones);

    pthread_mutex_lock(&mutex_new);
    list_add(cola_new, pcb);
    pthread_mutex_unlock(&mutex_new);
    pthread_cond_signal(&cond_new);
}

void crear_proceso_inicial(char* path_instrucciones) {
    crear_proceso_nuevo(path_instrucciones, 0);
}
