#include "registros.h"
#include <string.h>

static t_registros_cpu registros_cpu = {0};
t_registros_cpu* los_registros_de_la_cpu = &registros_cpu;

void* apuntar_a_registro(const char* nombre_registro, int* tamano) {
    if (strcmp(nombre_registro, "AX") == 0) { *tamano = 8;  return &los_registros_de_la_cpu->AX; }
    if (strcmp(nombre_registro, "BX") == 0) { *tamano = 8;  return &los_registros_de_la_cpu->BX; }
    if (strcmp(nombre_registro, "CX") == 0) { *tamano = 8;  return &los_registros_de_la_cpu->CX; }
    if (strcmp(nombre_registro, "DX") == 0) { *tamano = 8;  return &los_registros_de_la_cpu->DX; }
    if (strcmp(nombre_registro, "EAX") == 0) { *tamano = 32; return &los_registros_de_la_cpu->EAX; }
    if (strcmp(nombre_registro, "EBX") == 0) { *tamano = 32; return &los_registros_de_la_cpu->EBX; }
    if (strcmp(nombre_registro, "ECX") == 0) { *tamano = 32; return &los_registros_de_la_cpu->ECX; }
    if (strcmp(nombre_registro, "EDX") == 0) { *tamano = 32; return &los_registros_de_la_cpu->EDX; }
    if (strcmp(nombre_registro, "SI") == 0)  { *tamano = 32; return &los_registros_de_la_cpu->SI; }
    if (strcmp(nombre_registro, "DI") == 0)  { *tamano = 32; return &los_registros_de_la_cpu->DI; }
    if (strcmp(nombre_registro, "PC") == 0)  { *tamano = 32; return &los_registros_de_la_cpu->PC; }
    return NULL;
}

bool leer_registro_uint32(const char* nombre_registro, uint32_t* valor) {
    int tamano = 0;
    void* registro = apuntar_a_registro(nombre_registro, &tamano);
    if (registro == NULL) return false;
    if (tamano == 8)       *valor = *((uint8_t*)registro);
    else if (tamano == 32) *valor = *((uint32_t*)registro);
    else                   return false;
    return true;
}

bool escribir_registro_uint32(const char* nombre_registro, uint32_t valor) {
    int tamano = 0;
    void* registro = apuntar_a_registro(nombre_registro, &tamano);
    if (registro == NULL) return false;
    if (tamano == 8)       *((uint8_t*)registro)  = (uint8_t)valor;
    else if (tamano == 32) *((uint32_t*)registro) = valor;
    else                   return false;
    return true;
}
