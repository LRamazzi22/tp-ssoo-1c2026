#ifndef CICLO_CPU_H
#define CICLO_CPU_H

#include <utils/utils.h>

extern char* instruccion_a_decodificar;

void fetch(int);
int decode();
int execute(int);
void atender_kernel_memory(void);
int cpu_ejecutar_ciclo(void);

#endif