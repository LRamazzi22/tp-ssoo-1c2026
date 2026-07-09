#ifndef PLANIFICADOR_CORTO_PLAZO_H
#define PLANIFICADOR_CORTO_PLAZO_H

#include <stdbool.h>
#include <stdint.h>
#include <commons/config.h>
#include <utils/utils.h>

#define MAX_COLAS_CMN 32

typedef enum {
    ALG_FIFO,
    ALG_RR
} t_algoritmo_cola;

extern t_algoritmo_cola algoritmos_por_cola[MAX_COLAS_CMN];

void iniciar_planificacion_corto_plazo(char* algoritmo_elegido);
void parsear_queues_algorithms(const char* raw);
void* hilo_planificador_corto_plazo(void* _unused);
t_pcb* algoritmo_fifo(void);
t_pcb* algoritmo_round_robin(void);
t_pcb* algoritmo_colas_multinivel(void);
void notificar_cambio_prioridad(t_pcb* pcb);
void evaluar_desalojo_por_prioridad(t_pcb* recien_llegado);

#endif
