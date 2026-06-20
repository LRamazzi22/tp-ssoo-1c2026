#ifndef CICLO_CPU_H
#define CICLO_CPU_H

#include <utils/utils.h>

void fetch(int programCounter);
int  decode(void);
int  ejecutar_instruccion(int codigo_instruccion);
int  cpu_ejecutar_ciclo(void);

#endif // CICLO_CPU_H
