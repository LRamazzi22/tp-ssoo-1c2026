#ifndef PLANIFICADOR_LARGO_PLAZO_H
#define PLANIFICADOR_LARGO_PLAZO_H
#include <stdint.h>
#include <pthread.h>
#include <utils/utils.h>

void iniciar_planificacion_largo_plazo();
void* planificador_new_to_ready(void* _unused);
void* planificador_kernel_memory_listener(void* _unused);
void crear_proceso_nuevo(char* path_instrucciones, uint32_t pid, uint32_t prioridad);
void encolar_ready(t_pcb* pcb);
void encolar_block(t_pcb* pcb);

extern t_list* cola_block;
extern pthread_mutex_t mutex_block;
#endif