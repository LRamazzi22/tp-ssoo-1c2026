#include <planificador_corto_plazo.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <semaphore.h>
#include <unistd.h>
#include <commons/collections/list.h>
#include <commons/log.h>
#include <utils/utils.h>

extern t_log* logger;
extern t_list* cola_ready;
extern pthread_mutex_t mutex_ready;
extern pthread_cond_t cond_ready;
extern int cpu_socket_global;
extern pthread_mutex_t mutex_cpu_socket;
extern int quantum_global;
extern t_pcb* pcb_en_ejecucion;
extern pthread_mutex_t mutex_pcb_ejecucion;
extern sem_t sem_cpu_libre;

static char algoritmo[8];

typedef struct {
    uint32_t pid;
    int socket_cpu;
} t_args_quantum;

void iniciar_planificacion_corto_plazo(char* algoritmo_elegido) {
    strncpy(algoritmo, algoritmo_elegido, sizeof(algoritmo) - 1);
    algoritmo[sizeof(algoritmo) - 1] = '\0';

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

    // Si el proceso ya salió o se bloqueó antes del quantum, no mandamos nada
    pthread_mutex_lock(&mutex_pcb_ejecucion);
    bool sigue_corriendo = (pcb_en_ejecucion != NULL && pcb_en_ejecucion->pid == pid_a_interrumpir);
    pthread_mutex_unlock(&mutex_pcb_ejecucion);

    if (!sigue_corriendo) {
        return NULL;
    }

    t_paquete* paquete_interrupcion = crear_paquete(INTERRUPCION_QUANTUM);
    agregar_int_a_paquete(paquete_interrupcion, pid_a_interrumpir);
    enviar_paquete(paquete_interrupcion, socket_cpu);
    eliminar_paquete(paquete_interrupcion);

    log_debug(logger, "Quantum vencido para PID %u, se envió interrupción", pid_a_interrumpir);
    return NULL;
}

void* hilo_planificador_corto_plazo(void* _unused) {
    (void)_unused;

    while (1) {
        sem_wait(&sem_cpu_libre);

        pthread_mutex_lock(&mutex_ready);
        while (list_is_empty(cola_ready)) {
            pthread_cond_wait(&cond_ready, &mutex_ready);
        }
        t_pcb* pcb_a_ejecutar = list_remove(cola_ready, 0);
        pthread_mutex_unlock(&mutex_ready);

        // Esperamos a tener CPU disponible
        while (1) {
            pthread_mutex_lock(&mutex_cpu_socket);
            int socket_actual = cpu_socket_global;
            pthread_mutex_unlock(&mutex_cpu_socket);
            if (socket_actual != -1) break;
            usleep(50000);
        }

        if (pcb_a_ejecutar == NULL) {
            sem_post(&sem_cpu_libre);
            continue;
        }

        pcb_cambiar_estado(pcb_a_ejecutar, EXEC);

        pthread_mutex_lock(&mutex_pcb_ejecucion);
        pcb_en_ejecucion = pcb_a_ejecutar;
        pthread_mutex_unlock(&mutex_pcb_ejecucion);

        pthread_mutex_lock(&mutex_cpu_socket);
        int socket_cpu = cpu_socket_global;
        pthread_mutex_unlock(&mutex_cpu_socket);

        if (socket_cpu == -1) {
            // La CPU se desconectó justo ahora, devolvemos a READY y reintentamos
            pcb_cambiar_estado(pcb_a_ejecutar, READY);
            pthread_mutex_lock(&mutex_ready);
            list_add(cola_ready, pcb_a_ejecutar);
            pthread_mutex_unlock(&mutex_ready);
            pthread_cond_broadcast(&cond_ready);
            sem_post(&sem_cpu_libre);
            continue;
        }

        t_paquete* paquete_cpu = crear_paquete(EJECUTAR_PROCESO);
        agregar_int_a_paquete(paquete_cpu, pcb_a_ejecutar->pid);
        enviar_paquete(paquete_cpu, socket_cpu);
        eliminar_paquete(paquete_cpu);

        if (strcmp(algoritmo, "RR") == 0) {
            t_args_quantum* args = malloc(sizeof(t_args_quantum));
            args->pid = pcb_a_ejecutar->pid;
            args->socket_cpu = socket_cpu;

            pthread_t hilo_quantum;
            pthread_create(&hilo_quantum, NULL, hilo_cronometro_quantum, args);
            pthread_detach(hilo_quantum);
        }
    }
    return NULL;
}
