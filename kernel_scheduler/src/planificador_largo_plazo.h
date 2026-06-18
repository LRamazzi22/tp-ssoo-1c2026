#ifndef PLANIFICADOR_LARGO_PLAZO_H
#define PLANIFICADOR_LARGO_PLAZO_H
#include <stdint.h>
#include <pthread.h>

extern pthread_mutex_t mutex_km_write;

void iniciar_planificacion_largo_plazo(void);
void* planificador_new_to_ready(void* _unused);
void* planificador_kernel_memory_listener(void* _unused);
void crear_proceso_nuevo(char* path_instrucciones, uint32_t prioridad);
void crear_proceso_inicial(char* path_instrucciones);

#endif
