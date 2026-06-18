#ifndef ESTRUCTURAS_H
#define ESTRUCTURAS_H

#include <stdint.h>
#include <commons/collections/list.h>
#include <utils.h>


typedef struct {
    uint32_t id;
    uint32_t base;
    uint32_t limite;
} t_segmento;

typedef struct {
    uint32_t base;     
    uint32_t tamanio;  
} t_hueco_libre;

typedef struct {
    uint32_t pid;
    char** instrucciones;
    int num_instrucciones;
    t_registros_cpu contexto; 
    t_list* tabla_segmentos;
} t_proceso;

#endif 