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
extern int colas_cmn;
char algoritmo[6];

t_algoritmo_cola algoritmos_por_cola[MAX_COLAS_CMN];

typedef struct {
    uint32_t pid;
    int socket_cpu;
} t_args_quantum;

void parsear_queues_algorithms(const char* raw) {
    if (raw == NULL) return;

    char* copia = strdup(raw);
    char* inicio = copia;
    if (*inicio == '[') inicio++;
    char* fin = inicio + strlen(inicio) - 1;
    if (*fin == ']') *fin = '\0';

    char** tokens = string_split(inicio, ",");
    for (int i = 0; tokens[i] != NULL && i < MAX_COLAS_CMN; i++) {
        if (strstr(tokens[i], "RR") != NULL)
            algoritmos_por_cola[i] = ALG_RR;
        else
            algoritmos_por_cola[i] = ALG_FIFO;
    }

    for (int i = 0; tokens[i] != NULL; i++) free(tokens[i]);
    free(tokens);
    free(copia);
}

void iniciar_planificacion_corto_plazo(char* algoritmo_elegido) {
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

    usleep(quantum_global * 1000);

    t_paquete* paquete_interrupcion = crear_paquete(INTERRUPCION_QUANTUM);
    agregar_int_a_paquete(paquete_interrupcion, pid_a_interrumpir);
    enviar_paquete(paquete_interrupcion, socket_cpu);
    eliminar_paquete(paquete_interrupcion);

    log_info(logger, "Interrupción de fin de quantum enviada al PID %u", pid_a_interrumpir);

    return NULL;
}

static void lanzar_quantum(uint32_t pid) {
    t_args_quantum* args = malloc(sizeof(t_args_quantum));
    args->pid = pid;
    args->socket_cpu = cpu_socket_global;

    pthread_t hilo_quantum;
    pthread_create(&hilo_quantum, NULL, hilo_cronometro_quantum, args);
    pthread_detach(hilo_quantum);
}

/* CMN: recorre las colas de prioridad 0 (mas prioritaria) a N-1
   y saca el primer proceso de la primera cola no vacia.
   Aplica FIFO o RR segun QUEUES_ALGORITHMS. */
t_pcb* algoritmo_colas_multinivel() {
    if (list_is_empty(cola_ready)) return NULL;

    for (uint32_t prio = 0; prio < (uint32_t)colas_cmn; prio++) {
        // Buscar el primer proceso con esta prioridad (FIFO dentro de la cola)
        for (int i = 0; i < list_size(cola_ready); i++) {
            t_pcb* cand = list_get(cola_ready, i);
            if (cand != NULL && cand->prioridad_actual == prio) {
                list_remove(cola_ready, i);

                if (algoritmos_por_cola[prio] == ALG_RR) {
                    lanzar_quantum(cand->pid);
                }

                return cand;
            }
        }
    }

    // Si ningun proceso tiene prioridad valida (0..colas_cmn-1), tomamos el primero
    return list_remove(cola_ready, 0);
}

t_pcb* algoritmo_fifo() {
    if (list_is_empty(cola_ready)) {
        return NULL;
    }
    return list_remove(cola_ready, 0);
}

t_pcb* algoritmo_round_robin() {
    t_pcb* pcb = algoritmo_fifo();
    if (pcb != NULL) {
        lanzar_quantum(pcb->pid);
    }
    return pcb;
}

void notificar_cambio_prioridad(t_pcb* pcb) {
    if (pcb == NULL || pcb->estado != READY) return;
    if (strcmp(algoritmo, "CMN") != 0) return;

    if (desalojo_entre_colas && pcb_en_ejecucion != NULL
            && pcb->prioridad_actual < pcb_en_ejecucion->prioridad_actual) {
        if (cpu_socket_global != -1) {
            t_paquete* interrupcion = crear_paquete(INTERRUPCION_REQUEST);
            agregar_int_a_paquete(interrupcion, pcb_en_ejecucion->pid);
            enviar_paquete(interrupcion, cpu_socket_global);
            eliminar_paquete(interrupcion);
            log_info(logger, "## (%u) Prioridad: %u - Desalojado por cola más prioritaria por el proceso %u con prioridad %u",
                pcb_en_ejecucion->pid, pcb_en_ejecucion->prioridad_actual,
                pcb->pid, pcb->prioridad_actual);
        }
    }
}

void* hilo_planificador_corto_plazo(void* _unused) {
    while(1) {
        sem_wait(&sem_cpu_libre);
        sem_wait(&sem_ready);
        pthread_mutex_lock(&mutex_ready);

        t_pcb* pcb_a_ejecutar = NULL;

        if (strcmp(algoritmo, "FIFO") == 0) {
            pcb_a_ejecutar = algoritmo_fifo();
        } else if (strcmp(algoritmo, "RR") == 0) {
            pcb_a_ejecutar = algoritmo_round_robin();
        } else if (strcmp(algoritmo, "CMN") == 0) {
            pcb_a_ejecutar = algoritmo_colas_multinivel();
        } else {
            log_error(logger, "Algoritmo de planificacion no reconocido: %s", algoritmo);
        }
        pthread_mutex_unlock(&mutex_ready);

        while(cpu_socket_global == -1) {
            usleep(50000);
        }

        if (pcb_a_ejecutar == NULL) {
            sem_post(&sem_cpu_libre);
            sleep(1);
            continue;
        }

        pcb_a_ejecutar->estado = EXEC;
        pcb_en_ejecucion = pcb_a_ejecutar;

        log_info(logger, "## (%u) Pasa del estado READY al estado EXEC", pcb_a_ejecutar->pid);

        t_paquete* paquete_cpu = crear_paquete(EJECUTAR_PROCESO);
        agregar_int_a_paquete(paquete_cpu, pcb_a_ejecutar->pid);

        enviar_paquete(paquete_cpu, cpu_socket_global);
        eliminar_paquete(paquete_cpu);
    }
    return NULL;
}
