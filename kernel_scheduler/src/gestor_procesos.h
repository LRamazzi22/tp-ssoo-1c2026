#ifndef GESTOR_PROCESOS_H_
#define GESTOR_PROCESOS_H_

#include <stdint.h>
#include <utils/utils.h>

void gestor_procesos_inicializar(void);

uint32_t gestor_procesos_proximo_pid(void);

void gestor_procesos_registrar(t_pcb* pcb);
t_pcb* buscar_pcb_por_pid(uint32_t pid);
void gestor_procesos_eliminar(uint32_t pid);

#endif
