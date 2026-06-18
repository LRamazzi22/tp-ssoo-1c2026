#ifndef ALGORITMOS_H
#define ALGORITMOS_H

#include <stdint.h>

int buscar_hueco_best_fit(uint32_t tamanio_pedido);
int buscar_hueco_worst_fit(uint32_t tamanio_pedido);


extern int (*buscar_hueco_libre)(uint32_t);

// Función para inicializar (leer el config una sola vez)
void inicializar_algoritmo(const char* tipo_algoritmo);

#endif