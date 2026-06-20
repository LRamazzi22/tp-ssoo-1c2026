#ifndef REGISTROS_H
#define REGISTROS_H

#include <utils/utils.h>
#include <stdint.h>
#include <stdbool.h>

extern t_registros_cpu* los_registros_de_la_cpu;

void*  apuntar_a_registro(const char* nombre_registro, int* tamano);
bool   leer_registro_uint32(const char* nombre_registro, uint32_t* valor);
bool   escribir_registro_uint32(const char* nombre_registro, uint32_t valor);

#endif // REGISTROS_H
