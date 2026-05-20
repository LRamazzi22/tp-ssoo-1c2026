#ifndef PLANIFICADOR_LARGO_PLAZO_H
#define PLANIFICADOR_LARGO_PLAZO_H

void iniciar_planificacion_largo_plazo();
void* planificador_new_to_ready(void* _unused);
void* planificador_kernel_memory_listener(void* _unused);

#endif