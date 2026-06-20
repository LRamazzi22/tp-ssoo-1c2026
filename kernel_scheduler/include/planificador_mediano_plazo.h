#ifndef PLANIFICADOR_MEDIANO_PLAZO_H
#define PLANIFICADOR_MEDIANO_PLAZO_H

#include <stdbool.h>
#include <stdint.h>
#include <utils/utils.h>

typedef enum { ALG_FIFO = 0, ALG_RR = 1 } t_algo_cola;

// Inicializa las estructuras de colas multinivel a partir de parámetros básicos.
// `num_colas` es la cantidad de colas (prioridades 0..num_colas-1).
// `algoritmos_csv` es una cadena con algoritmos por cola separados por ',' (ej: "RR,FIFO,FIFO").
// `quantums_csv` es una cadena con quantums por cola separados por ',' (ej: "50,0,0").
// Devuelve true si inicializó correctamente.
bool cmn_init_from_csv(int num_colas, const char* algoritmos_csv, const char* quantums_csv);

// Destruye estructuras internas.
void cmn_destroy(void);

// Encola un PCB en su cola según `pcb->prioridad`. Devuelve true si encoló, false si prioridad inválida.
bool cmn_enqueue(t_pcb* pcb);

// Extrae el siguiente PCB a ejecutar respetando prioridades (0 es mayor prioridad).
// Retorna NULL si no hay procesos.
t_pcb* cmn_dequeue(void);

// Obtener algoritmo y quantum para una prioridad dada.
t_algo_cola cmn_algo_por_prioridad(uint32_t prioridad);
int cmn_quantum_por_prioridad(uint32_t prioridad);

// Consulta si hay procesos en las colas
bool cmn_has_processes(void);

#endif
