#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <semaphore.h>

#include <commons/collections/list.h>
#include <commons/log.h>

#include <planificador_largo_plazo.h>
#include <gestor_procesos.h>
#include <utils/utils.h>
#include <utils/protocol.h>

extern t_log* logger;
extern int fd_kernel_memory;
extern pthread_mutex_t mutex_km_write;

static t_list* cola_new;
t_list* cola_ready;

static pthread_mutex_t mutex_new = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_ready = PTHREAD_MUTEX_INITIALIZER;
sem_t sem_ready;

static pthread_mutex_t mutex_bsod = PTHREAD_MUTEX_INITIALIZER;
static bool bsod_flag = false;

void iniciar_planificacion_largo_plazo() {
    cola_new = list_create();
    cola_ready = list_create();

    sem_init(&sem_ready, 0, 0);
    gestor_procesos_inicializar();

    pthread_t hilo_new_to_ready;
    pthread_create(&hilo_new_to_ready, NULL, planificador_new_to_ready, NULL);
    pthread_detach(hilo_new_to_ready);

    pthread_t hilo_km;
    pthread_create(&hilo_km, NULL, planificador_kernel_memory_listener, NULL);
    pthread_detach(hilo_km);
}

void* planificador_new_to_ready(void* _unused) {
    (void)_unused;
    pthread_mutex_lock(&mutex_bsod);
    bool bsod = bsod_flag;
    pthread_mutex_unlock(&mutex_bsod);
    while (!bsod) {
        pthread_mutex_lock(&mutex_new);
        while (!list_is_empty(cola_new)) {
            t_pcb* pcb = list_remove(cola_new, 0);
            if (pcb) {
                encolar_ready(pcb);
            }
        }
        pthread_mutex_unlock(&mutex_new);
        sleep(1);
        pthread_mutex_lock(&mutex_bsod);
        bsod = bsod_flag;
        pthread_mutex_unlock(&mutex_bsod);
    }
    return NULL;
}

static void finalizar_proceso(t_pcb* pcb, const char* motivo) {
    if (!pcb) return;
    pcb_cambiar_estado(pcb, EXIT_PROCESS);
    log_info(logger, "## (%u) finalizó su ejecución con motivo de %s", pcb->pid, motivo);
    gestor_procesos_eliminar(pcb->pid);
    pcb_destruir(pcb);
}

static void finalizar_todos_los_procesos() {
    log_error(logger, "BSOD: finalizando todos los procesos por corrupción de memoria");

    pthread_mutex_lock(&mutex_new);
    while (!list_is_empty(cola_new)) {
        t_pcb* pcb = list_remove(cola_new, 0);
        finalizar_proceso(pcb, "CORRUPCIÓN DE MEMORIA");
    }
    pthread_mutex_unlock(&mutex_new);

    pthread_mutex_lock(&mutex_ready);
    while (!list_is_empty(cola_ready)) {
        t_pcb* pcb = list_remove(cola_ready, 0);
        finalizar_proceso(pcb, "CORRUPCIÓN DE MEMORIA");
    }
    pthread_mutex_unlock(&mutex_ready);
}

/* El KM listener ya no lee del socket de KM directamente.
   Toda la comunicación con KM es sincrónica bajo mutex_km_write.
   BSOD se detecta durante las operaciones sincrónicas. */
void* planificador_kernel_memory_listener(void* _unused) {
    (void)_unused;
    /* Hilo inactivo - la comunicación con KM es sincrónica */
    pause();
    return NULL;
}

uint32_t crear_proceso_nuevo(char* path_instrucciones, uint32_t prioridad) {
    uint32_t pid = gestor_procesos_proximo_pid();
    t_pcb* nuevo_pcb = pcb_crear(pid, prioridad);
    if (!nuevo_pcb) return UINT32_MAX;

    gestor_procesos_registrar(nuevo_pcb);

    log_info(logger, "## (%u) Se crea el proceso - Estado: %s", nuevo_pcb->pid, pcb_nombre_estado(nuevo_pcb->estado));

    // Registrar en Kernel Memory
    pthread_mutex_lock(&mutex_km_write);
    t_paquete* pkt = crear_paquete(REGISTRAR_PROCESO);
    agregar_int_a_paquete(pkt, (int)pid);
    agregar_a_paquete(pkt, path_instrucciones, strlen(path_instrucciones) + 1);
    enviar_paquete(pkt, fd_kernel_memory);
    eliminar_paquete(pkt);
    pthread_mutex_unlock(&mutex_km_write);

    pthread_mutex_lock(&mutex_new);
    list_add(cola_new, nuevo_pcb);
    pthread_mutex_unlock(&mutex_new);

    return pid;
}

void encolar_ready(t_pcb* pcb) {
    if (pcb == NULL) return;

    pthread_mutex_lock(&mutex_ready);
    list_add(cola_ready, pcb);
    pthread_mutex_unlock(&mutex_ready);

    pcb_cambiar_estado(pcb, READY);
    sem_post(&sem_ready);

    extern t_pcb* pcb_en_ejecucion;
    extern int cpu_socket_global;
    extern char algoritmo[];
    extern bool desalojo_entre_colas;

    // En CMN con desalojo: si el proceso nuevo tiene mayor prioridad (menor numero)
    // que el que esta ejecutando, interrumpir
    if (strcmp(algoritmo, "CMN") == 0 && desalojo_entre_colas) {
        if (pcb_en_ejecucion != NULL && pcb->prioridad_actual < pcb_en_ejecucion->prioridad_actual) {
            if (cpu_socket_global != -1) {
                t_paquete* paquete_interrupcion = crear_paquete(INTERRUPCION_REQUEST);
                agregar_int_a_paquete(paquete_interrupcion, pcb_en_ejecucion->pid);
                enviar_paquete(paquete_interrupcion, cpu_socket_global);
                eliminar_paquete(paquete_interrupcion);
                log_info(logger, "## (%u) Prioridad: %u - Desalojado por cola más prioritaria por el proceso %u con prioridad %u",
                    pcb_en_ejecucion->pid, pcb_en_ejecucion->prioridad_actual,
                    pcb->pid, pcb->prioridad_actual);
            }
        }
    }
}
