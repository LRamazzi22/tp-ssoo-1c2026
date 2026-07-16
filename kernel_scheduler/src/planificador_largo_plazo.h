#ifndef PLANIFICADOR_LARGO_PLAZO_H
#define PLANIFICADOR_LARGO_PLAZO_H
#include <stdint.h>
#include <utils/utils.h>

void iniciar_planificacion_largo_plazo();
void* finalizar_todos_los_procesos();
void* planificador_new_to_ready(void* _unused);
void* planificador_kernel_memory_listener(void* _unused);
uint32_t crear_proceso_nuevo(char* path_instrucciones, uint32_t prioridad);
void encolar_ready(t_pcb* pcb);
void encolar_ready_al_frente(t_pcb* pcb);
#endif