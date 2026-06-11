#include <planificador_corto_plazo.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <semaphore.h>
#include <commons/collections/list.h>
#include <commons/log.h>
#include <utils/utils.h>

extern t_log* logger;
extern t_list* cola_ready;
extern pthread_mutex_t mutex_ready;
extern pthread_cond_t cond_ready;
extern int cpu_socket_global; // Se usa para verificar si la cpu esta conectada
extern int quantum_global;
extern t_pcb* pcb_en_ejecucion;
extern sem_t sem_cpu_libre;
char algoritmo[6];
// Struct para ver en el cpu esta cada proceso y poder tirar la interrupcion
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
    free(argumentos); // Liberamos la memoria del struct que pasamos

    // usleep espera microsegundos, así que multiplicamos el quantum (ms) por 1000
    usleep(quantum_global * 1000);

    // TODO: Acá idealmente deberías chequear si el PID sigue ejecutando
    // (con una variable global `pid_en_ejecucion` por ejemplo).
    // Si ya hizo un EXIT o una IO antes de que termine el quantum, no mandamos nada.

    // Si sigue ejecutando, le mandamos el hachazo:
    t_paquete* paquete_interrupcion = crear_paquete(INTERRUPCION_QUANTUM);
    agregar_int_a_paquete(paquete_interrupcion, pid_a_interrumpir);
    enviar_paquete(paquete_interrupcion, socket_cpu);
    eliminar_paquete(paquete_interrupcion);

    log_info(logger, "Interrupción de fin de quantum enviada al PID %u", pid_a_interrumpir);

    return NULL;
}

void algoritmo_colas_multinivel(){

}

// Nota: estas funciones asumen que el llamador ya posee `mutex_ready`
// para proteger el acceso a `cola_ready`.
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

void* hilo_planificador_corto_plazo(void* _unused) {
    while(1) {
        sem_wait(&sem_cpu_libre);
        pthread_mutex_lock(&mutex_ready);
        
        while(list_is_empty(cola_ready)) {
            pthread_cond_wait(&cond_ready, &mutex_ready);
        }

       
        t_pcb* pcb_a_ejecutar = NULL;

        if (strcmp(algoritmo, "FIFO") == 0) {
            pcb_a_ejecutar = algoritmo_fifo();
        } else if (strcmp(algoritmo, "RR") == 0) {
            pcb_a_ejecutar = algoritmo_round_robin();
        } else if (strcmp(algoritmo, "CMN") == 0) {
            // pcb_a_ejecutar = algoritmo_colas_multinivel(); // pendiente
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
        
        // NOTA: Acá el hilo de corto plazo frena. No puede mandar otro proceso 
        // hasta que la CPU le devuelva el actual.
        // La lógica de recepción la vamos a manejar en el atender_cliente del main.
    }
    return NULL;
}