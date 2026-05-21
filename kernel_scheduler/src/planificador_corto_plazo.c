#include <planificador_corto_plazo.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <commons/collections/list.h>
#include <commons/log.h>
#include <utils/utils.h>

extern t_log* logger;
extern t_list* cola_ready;
extern pthread_mutex_t mutex_ready;
extern pthread_cond_t cond_ready;
extern int cpu_socket_global; // Se usa para verificar si la cpu esta conectada

char algoritmo[6];

void iniciar_planificacion_corto_plazo(char* algoritmo_elegido){
    strcpy(algoritmo, algoritmo_elegido);
    pthread_t hilo_pcp;
    pthread_create(&hilo_pcp, NULL, hilo_planificador_corto_plazo, NULL);
    pthread_detach(hilo_pcp);
}

void algoritmo_round_robin(){

}

void algoritmo_colas_multinivel(){

}

void* hilo_planificador_corto_plazo(void* _unused) {
    while(1) {
        pthread_mutex_lock(&mutex_ready);
        
        while(list_is_empty(cola_ready)) {
            pthread_cond_wait(&cond_ready, &mutex_ready);
        }

       
        t_pcb* pcb_a_ejecutar = NULL;

        if (strcmp(algoritmo, "FIFO") == 0) {
            pcb_a_ejecutar = list_remove(cola_ready, 0); 
        } 
        else if (strcmp(algoritmo, "RR") == 0) {
            // algoritmo_round_robin();
        } 
        else if (strcmp(algoritmo, "CMN") == 0) {
            // algoritmo_colas_multinivel();
        } 
        else {
            log_error(logger, "Algoritmo de planificacion no reconocido: %s", algoritmo);
        }
        pthread_mutex_unlock(&mutex_ready);

        while(cpu_socket_global == -1) {
            usleep(50000); // Esperamos 50ms para no quemar el procesador
        }

        pcb_a_ejecutar->estado = EXEC;
        
        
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