#ifndef MMU_H
#define MMU_H

#include <utils/utils.h>

// Traduce una direccion logica a fisica usando la tabla de segmentos del proceso.
// Retorna 0 si la traduccion fue exitosa, -1 si hay Segmentation Fault.
int mmu_traducir(uint32_t dir_logica, uint32_t tamanio, uint32_t* dir_fisica);

#endif // MMU_H