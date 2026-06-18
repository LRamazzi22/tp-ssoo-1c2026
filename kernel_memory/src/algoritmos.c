#include <stdint.h>
#include <estructuras.h>
#include <algoritmos.h>


extern t_list* lista_huecos_libres;

int buscar_hueco_best_fit(uint32_t tamanio_pedido) {
    int indice_elegido = -1;
    
   
    uint32_t menor_sobrante = UINT32_MAX; 

    for (int i = 0; i < list_size(lista_huecos_libres); i++) {
        t_hueco_libre* hueco = list_get(lista_huecos_libres, i);

        //
        if (hueco->tamanio >= tamanio_pedido) {
            
            uint32_t sobrante = hueco->tamanio - tamanio_pedido;
            
           
            if (sobrante < menor_sobrante) {
                menor_sobrante = sobrante;
                indice_elegido = i;
            }
        }
    }

    return indice_elegido;
}

int buscar_hueco_worst_fit(uint32_t tamanio_pedido) {
    int indice_elegido = -1;
    
   
    uint32_t mayor_sobrante = 0; 

    for (int i = 0; i < list_size(lista_huecos_libres); i++) {
        t_hueco_libre* hueco = list_get(lista_huecos_libres, i);

        //
        if (hueco->tamanio >= tamanio_pedido) {
            
            uint32_t sobrante = hueco->tamanio - tamanio_pedido;
            
           
            if (sobrante > mayor_sobrante) {
                mayor_sobrante = sobrante;
                indice_elegido = i;
            }
        }
    }

    return indice_elegido;
}

int (*buscar_hueco_libre)(uint32_t) = NULL;

void inicializar_algoritmo(const char* tipo_algoritmo) {
    if (strcmp(tipo_algoritmo, "BEST") == 0) {
        buscar_hueco_libre = buscar_hueco_best_fit;
        log_info(logger, "Algoritmo de asignación inicializado: BEST FIT");
    } 
    else if (strcmp(tipo_algoritmo, "WORST") == 0) {
        buscar_hueco_libre = buscar_hueco_worst_fit;
        log_info(logger, "Algoritmo de asignación inicializado: WORST FIT");
    } 
    else {
        log_error(logger, "Algoritmo desconocido '%s'", tipo_algoritmo);
    }
}