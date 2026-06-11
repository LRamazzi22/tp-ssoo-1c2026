#include "mmu.h"
#include "contexto.h"
#include "main.h"

int mmu_traducir(uint32_t dir_logica, uint32_t tamanio, uint32_t* dir_fisica) {
    //calcular numero de segmento y desplazamiento dentro del segmento
    uint32_t num_segmento = dir_logica / segment_max_size;
    uint32_t desplazamiento = dir_logica % segment_max_size;

    //buscar el segmento en la tabla del proceso actual
    t_segmento* seg = NULL;
    for (int i = 0; i < num_segmentos; i++) {
        if (tabla_segmentos[i].id == num_segmento) {
            seg = &tabla_segmentos[i];
            break;
        }
    }

    // Si no encontramos el segmento, el proceso esta accediendo a un numero
    // de segmento que nunca fue creado con MEM_ALLOC => Segmentation Fault.
    if (seg == NULL) {
        log_error(logger, "## PID: %u - MMU: segmento %u no existe en la tabla de segmentos",
                  pid_en_ejecucion, num_segmento);
        return -1;
    }

    //verificar que el acceso no supera el límite del segmento
    // Usamos uint32_t en la suma para evitar overflow: si desplazamiento
    // y tamanio son ambos uint32_t, la suma también lo es y no desborda
    // para los valores que maneja este TP.
    if (desplazamiento + tamanio > seg->limite) {
        log_error(logger,
                  "## PID: %u - MMU: SEGMENTATION FAULT - "
                  "dir_logica: %u, desplazamiento: %u, tamanio: %u, limite: %u",
                  pid_en_ejecucion, dir_logica, desplazamiento, tamanio, seg->limite);
        return -1;
    }

    //calcular direccion fisica
    *dir_fisica = seg->base + desplazamiento;

    log_debug(logger,
              "## PID: %u - MMU: dir_logica %u → dir_fisica %u (seg %u, base %u, desp %u)",
              pid_en_ejecucion, dir_logica, *dir_fisica, num_segmento, seg->base, desplazamiento);

    return 0;
}