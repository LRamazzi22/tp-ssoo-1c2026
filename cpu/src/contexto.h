#ifndef CONTEXTO_H
#define CONTEXTO_H

#include <utils/utils.h>

extern t_segmento* tabla_segmentos;
extern int num_segmentos;
extern uint32_t    segment_max_size;

void pedir_contexto_a_km(void);
void actualizar_contexto_en_km(void);

#endif // CONTEXTO_H