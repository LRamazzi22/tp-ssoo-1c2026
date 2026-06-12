#ifndef CONEXIONES_H
#define CONEXIONES_H

#include <stdint.h>

extern char* instruccion_a_decodificar;

int atender_kernel_memory(void);
int check_interrupt(void);

// Lee `tamanio` bytes desde dir_fisica en KM, escribe el resultado en `destino`.
// Retorna 0 si tuvo exito, -1 si hubo error.
int leer_memoria_fisica(uint32_t dir_fisica, uint32_t tamanio, void* destino);

// Escribe `tamanio` bytes desde `origen` en dir_fisica en KM.
// Retorna 0 si tuvo exito, -1 si hubo error.
int escribir_memoria_fisica(uint32_t dir_fisica, uint32_t tamanio, const void* origen);

#endif // CONEXIONES_H
