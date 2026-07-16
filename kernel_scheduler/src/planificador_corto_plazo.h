#ifndef PLANIFICADOR_CORTO_PLAZO_H
#define PLANIFICADOR_CORTO_PLAZO_H

#include <stdbool.h>
#include <stdint.h>
#include <commons/config.h>
#include <utils/utils.h>

void iniciar_planificacion_corto_plazo(char* algoritmo_elegido);
void* hilo_planificador_corto_plazo(void* _unused);
t_pcb* algoritmo_fifo();
t_pcb* algoritmo_round_robin();
t_pcb* algoritmo_colas_multinivel();
void notificar_cambio_prioridad(t_pcb* pcb);

#endif
