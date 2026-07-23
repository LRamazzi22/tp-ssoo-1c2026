#ifndef PLANIFICADOR_CORTO_PLAZO_H
#define PLANIFICADOR_CORTO_PLAZO_H

#include <stdbool.h>
#include <stdint.h>
#include <commons/config.h>
#include <utils/utils.h>
#include <gestor_cpus.h>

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

/* Vuelve a despachar 'pcb' en la MISMA CPU que lo devolvió, sin pasar por
   READY. Lo usan las syscalls de memoria y de mutex. Respeta la pausa de
   planificación de una compactación en curso. Devuelve false si la CPU ya no
   está disponible (el llamador debe reencolar el Proceso a READY). */
bool despachar_en_cpu(t_cpu* cpu, t_pcb* pcb);

#endif
