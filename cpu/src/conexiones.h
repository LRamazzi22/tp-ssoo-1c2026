#ifndef CONEXIONES_H
#define CONEXIONES_H

#include <stdint.h>

extern char* instruccion_a_decodificar;

// Conexión directa a un Memory Stick. La CPU obtiene el mapa desde Kernel
// Memory (INFO_MEMORIA) y abre un socket por stick.
typedef struct {
    uint32_t base_global;   // Dirección física donde arranca este stick
    uint32_t tamanio;       // Cantidad de bytes del stick
    int      fd;            // Socket directo CPU → Memory Stick
} t_stick_conn;

int atender_kernel_memory(void);
int check_interrupt(void);

// Pide a Kernel Memory el mapa de Memory Sticks y abre una conexión directa
// a cada uno (handshake MODULO_CPU con `mi_id`). Retorna 0 si tuvo éxito.
int cpu_conectar_sticks(const char* mi_id);

// Lee `tamanio` bytes desde dir_fisica en KM, escribe el resultado en `destino`.
// Retorna 0 si tuvo exito, -1 si hubo error.
int leer_memoria_fisica(uint32_t dir_fisica, uint32_t tamanio, void* destino);

// Escribe `tamanio` bytes desde `origen` en dir_fisica en KM.
// Retorna 0 si tuvo exito, -1 si hubo error.
int escribir_memoria_fisica(uint32_t dir_fisica, uint32_t tamanio, const void* origen);

#endif // CONEXIONES_H
