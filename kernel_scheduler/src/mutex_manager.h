#ifndef MUTEX_MANAGER_H_
#define MUTEX_MANAGER_H_

#include <stdbool.h>
#include <stdint.h>
#include <utils/utils.h>

void mutex_manager_inicializar(void);

void mutex_manager_crear(uint32_t pid, const char* nombre);
bool mutex_manager_lock(t_pcb* pcb, const char* nombre);
bool mutex_manager_unlock(uint32_t pid, const char* nombre);

void mutex_manager_liberar_de_proceso(t_pcb* pcb);
void mutex_manager_quitar_de_colas_de_espera(t_pcb* pcb);

#endif
