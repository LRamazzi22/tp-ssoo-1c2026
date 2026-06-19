#include <planificador_corto_plazo.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <semaphore.h>
#include <commons/collections/list.h>
#include <commons/log.h>
#include <utils/utils.h>
#include <utils/protocol.h>

extern t_log* logger;
extern t_list* cola_ready;
extern pthread_mutex_t mutex_ready;
extern sem_t sem_ready;
extern int cpu_socket_global;
extern int quantum_global;
extern t_pcb* pcb_en_ejecucion;
extern sem_t sem_cpu_libre;
extern bool desalojo_entre_colas;
char algoritmo[6];

typedef struct {
    uint32_t pid;
    int socket_cpu;
} t_args_quantum;

void iniciar_planificacion_corto_plazo(char* algoritmo_elegido){
    strcpy(algoritmo, algoritmo_elegido);
    pthread_t hilo_pcp;
    pthread_create(&hilo_pcp, NULL, hilo_planificador_corto_plazo, NULL);
    pthread_detach(hilo_pcp);
}

void* hilo_cronometro_quantum(void* args) {
    t_args_quantum* argumentos = (t_args_quantum*) args;
    uint32_t pid_a_interrumpir = argumentos->pid;
    int socket_cpu = argumentos->socket_cpu;
    free(argumentos);

    // usleep espera microsegundos, así que multiplicamos el quantum (ms) por 1000
    usleep(quantum_global * 1000);

    // Si sigue ejecutando, le mandamos el hachazo:
    t_paquete* paquete_interrupcion = crear_paquete(INTERRUPCION_QUANTUM);
    agregar_int_a_paquete(paquete_interrupcion, pid_a_interrumpir);
    enviar_paquete(paquete_interrupcion, socket_cpu);
    eliminar_paquete(paquete_interrupcion);

    log_info(logger, "Interrupción de fin de quantum enviada al PID %u", pid_a_interrumpir);

    return NULL;
}

t_pcb* algoritmo_colas_multinivel(){
    if (list_is_empty(cola_ready)) return NULL;

    int best_idx = 0;
    t_pcb* best = list_get(cola_ready, 0);
    for (int i = 1; i < list_size(cola_ready); i++) {
        t_pcb* cand = list_get(cola_ready, i);
        if (cand != NULL && cand->prioridad_actual > best->prioridad_actual) {
            best = cand;
            best_idx = i;
        }
    }
    // Remover y devolver el PCB más prioritario
    return list_remove(cola_ready, best_idx);
}

t_pcb* algoritmo_fifo(){
    if (list_is_empty(cola_ready)) {
        return NULL;
    }
    return list_remove(cola_ready, 0);
}

t_pcb* algoritmo_round_robin(){
    t_pcb* pcb = algoritmo_fifo();
    if (pcb != NULL) {
        t_args_quantum* args = malloc(sizeof(t_args_quantum));
        args->pid = pcb->pid;
        args->socket_cpu = cpu_socket_global;

        pthread_t hilo_quantum;
        pthread_create(&hilo_quantum, NULL, hilo_cronometro_quantum, args);
        pthread_detach(hilo_quantum);
    }
    return pcb;
}

void notificar_cambio_prioridad(t_pcb* pcb) {
    if (pcb == NULL || pcb->estado != READY) return;
    if (strcmp(algoritmo, "CMN") != 0) return; // en FIFO/RR la prioridad no tiene injerencia

    pthread_mutex_lock(&mutex_ready);
    for (int i = 0; i < list_size(cola_ready); i++) {
        t_pcb* item = list_get(cola_ready, i);
        if (item == pcb) {
            list_remove(cola_ready, i);
            list_add_in_index(cola_ready, 0, pcb);
            break;
        }
    }
    pthread_mutex_unlock(&mutex_ready);

    if (desalojo_entre_colas && pcb_en_ejecucion != NULL
            && pcb->prioridad_actual > pcb_en_ejecucion->prioridad_actual) {
        if (cpu_socket_global != -1) {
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

void* hilo_planificador_corto_plazo(void* _unused) {
    while(1) {
        sem_wait(&sem_cpu_libre);
        /* Esperar a que haya un PCB en READY */
        sem_wait(&sem_ready);
        pthread_mutex_lock(&mutex_ready);

        t_pcb* pcb_a_ejecutar = NULL;

        if (strcmp(algoritmo, "FIFO") == 0) {
            pcb_a_ejecutar = algoritmo_fifo();
        } else if (strcmp(algoritmo, "RR") == 0) {
            pcb_a_ejecutar = algoritmo_round_robin();
        } else if (strcmp(algoritmo, "CMN") == 0) {
            pcb_a_ejecutar = algoritmo_colas_multinivel(); // PENDIENTE!!
        } else {
            log_error(logger, "Algoritmo de planificacion no reconocido: %s", algoritmo);
        }
        pthread_mutex_unlock(&mutex_ready);

        while(cpu_socket_global == -1) {
            usleep(50000); // Esperamos 50ms para no quemar el procesador
        }

        if (pcb_a_ejecutar == NULL) {
            sem_post(&sem_cpu_libre); // Si falló algo, devolvemos la CPU
            sleep(1);
            continue;
        }   

        pcb_a_ejecutar->estado = EXEC;
        pcb_en_ejecucion = pcb_a_ejecutar;
        
        log_info(logger, "## (%u) Pasa del estado READY al estado EXEC", pcb_a_ejecutar->pid);

        // Le mandamos el PID a la CPU para que arranque a ejecutar
        t_paquete* paquete_cpu = crear_paquete(EJECUTAR_PROCESO);
        agregar_int_a_paquete(paquete_cpu, pcb_a_ejecutar->pid);
        
        enviar_paquete(paquete_cpu, cpu_socket_global);
        eliminar_paquete(paquete_cpu);
    }
    return NULL;
}