#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>

#include <commons/collections/list.h>
#include <commons/log.h>

#include <planificador_largo_plazo.h>
#include <gestor_procesos.h>
#include <utils/utils.h>

extern t_log* logger;
extern int fd_kernel_memory;

static t_list* cola_new;
t_list* cola_ready;

static pthread_mutex_t mutex_new = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_ready = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t cond_ready = PTHREAD_COND_INITIALIZER;
static pthread_cond_t cond_new = PTHREAD_COND_INITIALIZER;

static pthread_mutex_t mutex_bsod = PTHREAD_MUTEX_INITIALIZER;
static bool bsod_flag = false;

static void registrar_proceso_en_kernel_memory(uint32_t pid, const char* path) {
    t_paquete* paquete = crear_paquete(REGISTRAR_PROCESO);
    agregar_int_a_paquete(paquete, (int)pid);
    agregar_a_paquete(paquete, (void*)path, strlen(path) + 1);
    enviar_paquete(paquete, fd_kernel_memory);
    eliminar_paquete(paquete);
    log_debug(logger, "REGISTRAR_PROCESO enviado a Kernel Memory - PID: %u - Path: %s", pid, path);
}

void iniciar_planificacion_largo_plazo(void) {
    cola_new = list_create();
    cola_ready = list_create();

    pthread_t hilo_new_to_ready;
    pthread_create(&hilo_new_to_ready, NULL, planificador_new_to_ready, NULL);
    pthread_detach(hilo_new_to_ready);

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
            bool bsod_chk = bsod_flag;
            pthread_mutex_unlock(&mutex_bsod);
            if (bsod_chk) {
                pthread_mutex_unlock(&mutex_new);
                return NULL;
            }
        }

        t_pcb* pcb = list_remove(cola_new, 0);
        pthread_mutex_unlock(&mutex_new);

        if (pcb == NULL) continue;

        pcb_cambiar_estado(pcb, READY);

        pthread_mutex_lock(&mutex_ready);
        list_add(cola_ready, pcb);
        pthread_mutex_unlock(&mutex_ready);
        pthread_cond_broadcast(&cond_ready);
    }
    return NULL;
}

static void finalizar_proceso(t_pcb* pcb, const char* motivo) {
    if (pcb == NULL) return;
    log_info(logger, "## (%u) finalizó su ejecución con motivo de %s", pcb->pid, motivo);
    gestor_procesos_eliminar(pcb->pid);
    pcb_destruir(pcb);
}

static void finalizar_todos_los_procesos(void) {
    log_error(logger, "BSOD: finalizando todos los procesos por corrupción de memoria");

    pthread_mutex_lock(&mutex_new);
    while (!list_is_empty(cola_new)) {
        t_pcb* pcb = list_remove(cola_new, 0);
        finalizar_proceso(pcb, "CORRUPCION_MEMORIA");
    }
    pthread_mutex_unlock(&mutex_new);

    pthread_mutex_lock(&mutex_ready);
    while (!list_is_empty(cola_ready)) {
        t_pcb* pcb = list_remove(cola_ready, 0);
        finalizar_proceso(pcb, "CORRUPCION_MEMORIA");
    }
    pthread_mutex_unlock(&mutex_ready);
}

void* planificador_kernel_memory_listener(void* _unused) {
    (void)_unused;
    char codigo;

    while (1) {
        pthread_mutex_lock(&mutex_bsod);
        bool bsod = bsod_flag;
        pthread_mutex_unlock(&mutex_bsod);
        if (bsod) break;

        ssize_t r = recv(fd_kernel_memory, &codigo, 1, MSG_PEEK);
        if (r <= 0) {
            sleep(1);
            continue;
        }

        recv(fd_kernel_memory, &codigo, 1, 0);

        if (codigo == 'C') {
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
    }
    return NULL;
}

void crear_proceso_nuevo(char* path_instrucciones, uint32_t prioridad) {
    uint32_t pid = gestor_procesos_proximo_pid();
    t_pcb* pcb = pcb_crear(pid, prioridad);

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
