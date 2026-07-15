#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <semaphore.h>

#include <commons/collections/list.h>
#include <commons/log.h>

#include <planificador_largo_plazo.h>
#include <utils/utils.h>
#include <utils/protocol.h>

extern t_log* logger;
extern int fd_kernel_memory;
extern t_pcb* pcb_en_ejecucion;

static t_list* cola_new;
t_list* cola_ready;
t_list* cola_block;

static pthread_mutex_t mutex_new = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_ready = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_block = PTHREAD_MUTEX_INITIALIZER;
sem_t sem_ready;
static sem_t sem_new;


void iniciar_planificacion_largo_plazo(){
    cola_new = list_create();
    cola_ready = list_create();
    cola_block = list_create();

    sem_init(&sem_ready, 0, 0); 
    sem_init(&sem_new, 0, 0);

    // Inicializamos el hilo que mueve los procesos de NEW a READY
    pthread_t hilo_new_to_ready;
    pthread_create(&hilo_new_to_ready, NULL, planificador_new_to_ready, NULL);
    pthread_detach(hilo_new_to_ready);

    // Inicializamos el hilo que escucha notificaciones de Kernel Memory
    pthread_t hilo_km;
    pthread_create(&hilo_km, NULL, planificador_kernel_memory_listener, NULL);
    pthread_detach(hilo_km);
}

void* planificador_new_to_ready(void* _unused){
    (void)_unused; // Sino salta un warning
    while (1) { 
        sem_wait(&sem_new); // Esperamos a que creemos un proceso nuevo
        pthread_mutex_lock(&mutex_new);
        t_pcb* pcb = list_is_empty(cola_new) ? NULL : list_remove(cola_new, 0); // Tomamos el PCB del primer proceso en NEW
        pthread_mutex_unlock(&mutex_new);
        if (pcb) {
            encolar_ready(pcb); // Encolamos en READY el PBC tomado de cola_new
        }
    }
    return NULL;
}

void crear_proceso_nuevo(char* path_instrucciones, uint32_t pid, uint32_t prioridad){
    t_pcb* nuevo_pcb = pcb_crear(pid, prioridad);
    if (!nuevo_pcb) return;

    log_info(logger, "## (%u) Se crea el proceso - Estado: NEW", nuevo_pcb->pid);

    /* Creamos el paquete para registrar el proceso en Kernel Memory */
    t_paquete* paquete = crear_paquete(REGISTRAR_PROCESO);
    agregar_int_a_paquete(paquete, (int)pid);
    agregar_a_paquete(paquete, path_instrucciones, strlen(path_instrucciones) + 1);
    enviar_paquete(paquete, fd_kernel_memory);
    eliminar_paquete(paquete);
    
    pthread_mutex_lock(&mutex_new);
    list_add(cola_new, nuevo_pcb); // Agregamos el PCB del nuevo proceso a cola_new
    pthread_mutex_unlock(&mutex_new);

    sem_post(&sem_new); // Mandamos la señal a planificador_new_to_ready para mover el proceso a READY
}

static void finalizar_proceso(t_pcb* pcb, const char* motivo){
	if (!pcb) return;
	pcb_cambiar_estado(pcb, EXIT_PROCESS);
	log_info(logger, "## (%u) finalizó su ejecución con motivo de %s", pcb->pid, motivo);
	pcb_destruir(pcb);
}

static void finalizar_todos_los_procesos(){
    log_error(logger, "BSOD: finalizando todos los procesos por corrupción de memoria");

    // Finalizamos el proceso en ejecución
    if (pcb_en_ejecucion != NULL) {
        finalizar_proceso(pcb_en_ejecucion, "BSOD");
        pcb_en_ejecucion = NULL;
    }

    // Finalizamos los procesos en la cola NEW
    pthread_mutex_lock(&mutex_new);
    while (!list_is_empty(cola_new)){
        t_pcb* pcb = list_remove(cola_new, 0);
        finalizar_proceso(pcb, "BSOD");
    }
    pthread_mutex_unlock(&mutex_new);

    // Finalizamos los procesos en la cola READY
    pthread_mutex_lock(&mutex_ready);
    while (!list_is_empty(cola_ready)){
        t_pcb* pcb = list_remove(cola_ready, 0);
        finalizar_proceso(pcb, "BSOD");
    }
    pthread_mutex_unlock(&mutex_ready);

    // Finalizamos los procesos en la cola BLOCK
    pthread_mutex_lock(&mutex_block);
    while (!list_is_empty(cola_block)){
        t_pcb* pcb = list_remove(cola_block, 0);
        finalizar_proceso(pcb, "BSOD");
    }
    pthread_mutex_unlock(&mutex_block);
}

void* planificador_kernel_memory_listener(void* _unused){
    (void)_unused;
    while (1) {
        int cod_op = recibir_operacion(fd_kernel_memory); // Esperamos a recibir una operación de Kernel Memory
        if (cod_op == -1) {
            log_error(logger, "Kernel Memory desconectado inesperadamente");
            sleep(1);
            continue;
        }
        if (cod_op == NOTIFICAR_BSOD) { // El Kernel Memory nos notifica que detectó BSOD (corrupción de memoria)
            log_error(logger, "Notificación de Kernel Memory: corrupción detectada (BSOD)");
            finalizar_todos_los_procesos(); // Finalizamos todos los procesos con el motivo "BSOD"
            log_error(logger, "Kernel Scheduler finaliza por BSOD");
            _exit(EXIT_FAILURE); // Salimos del proceso del Kernel Scheduler
        }
    }
    return NULL;
}

void encolar_ready(t_pcb* pcb) {
    if (pcb == NULL) return;

    pcb_cambiar_estado(pcb, READY);

    pthread_mutex_lock(&mutex_ready);
    list_add(cola_ready, pcb); // Agregamos el PCB a la cola READY
    pthread_mutex_unlock(&mutex_ready);

    sem_post(&sem_ready); // Avisamos al planificador de corto plazo que hay un proceso en READY

    extern int cpu_socket_global;
    extern char algoritmo[];
    extern bool desalojo_entre_colas;

    if (strcmp(algoritmo, "CMN") == 0 && desalojo_entre_colas) { // Si estamos usando Colas Multinivel y hay desalojo entre colas
        if (pcb_en_ejecucion != NULL && pcb->prioridad_actual > pcb_en_ejecucion->prioridad_actual) { // Si la prioridad del proceso en ejecución es menor que la del proceso encolado
            if (cpu_socket_global != -1) { // Hay una CPU conectada
                /* Mandamos interrupción a la CPU */
                t_paquete* paquete_interrupcion = crear_paquete(INTERRUPCION_QUANTUM);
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

void encolar_block(t_pcb* pcb) {
    if (pcb == NULL) return;

    pcb_cambiar_estado(pcb, BLOCK);

    pthread_mutex_lock(&mutex_block);
    list_add(cola_block, pcb);
    pthread_mutex_unlock(&mutex_block);
}