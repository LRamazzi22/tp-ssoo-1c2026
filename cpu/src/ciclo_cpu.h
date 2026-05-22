#ifndef CICLO_CPU_H
#define CICLO_CPU_H

#include <utils/utils.h>



void fetch(int programCounter);
int  decode(void);
int  ejecutar_instruccion(int codigo_instruccion);
int  check_interrupt(void);
int  atender_kernel_memory(void);
int  cpu_ejecutar_ciclo(void);

void set(char* nombre_registro, int num);
void sum(char* nombre_registro_destino, char* nombre_registro_origen);
void sub(char* nombre_registro_destino, char* nombre_registro_origen);
void jnz(char* nombre_registro, int nuevo_pc);

#endif