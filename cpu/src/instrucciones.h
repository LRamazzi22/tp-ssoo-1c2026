#ifndef INSTRUCCIONES_H
#define INSTRUCCIONES_H

void set(char* nombre_registro, int num);
void sum(char* nombre_registro_destino, char* nombre_registro_origen);
void sub(char* nombre_registro_destino, char* nombre_registro_origen);
void jnz(char* nombre_registro, int nuevo_pc);

#endif // INSTRUCCIONES_H
