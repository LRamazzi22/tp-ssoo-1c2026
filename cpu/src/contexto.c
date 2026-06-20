#include "contexto.h"
#include "registros.h"
#include "main.h"
#include <stdlib.h>
#include <string.h>

t_segmento* tabla_segmentos = NULL;
int num_segmentos = 0;
uint32_t segment_max_size = 0;

void pedir_contexto_a_km(void) {
    // Enviar pedido
    t_paquete* pkt = crear_paquete(PEDIR_CONTEXTO);
    agregar_int_a_paquete(pkt, (int)pid_en_ejecucion);
    enviar_paquete(pkt, cpu_cliente_kernel_memory);
    eliminar_paquete(pkt);

    // Recibir respuesta (mismo op_code PEDIR_CONTEXTO)
    int cod_op = recibir_operacion(cpu_cliente_kernel_memory);
    if (cod_op != PEDIR_CONTEXTO) {
        log_error(logger, "pedir_contexto: respuesta inesperada %d", cod_op);
        return;
    }

    int tamanio_buffer = 0;
    void* buffer = recibir_buffer(&tamanio_buffer, cpu_cliente_kernel_memory);
    if (buffer == NULL) {
        log_error(logger, "pedir_contexto: no se pudo recibir buffer");
        return;
    }

    int desplazamiento = 0;

    // Leer registros
    int tam_ctx = 0;
    memcpy(&tam_ctx, buffer + desplazamiento, sizeof(int));
    desplazamiento += sizeof(int);
    memcpy(los_registros_de_la_cpu, buffer + desplazamiento, sizeof(t_registros_cpu));
    desplazamiento += tam_ctx;

    // Leer cantidad de segmentos
    int tam_num_seg = 0;
    memcpy(&tam_num_seg, buffer + desplazamiento, sizeof(int));
    desplazamiento += sizeof(int);
    int n = 0;
    memcpy(&n, buffer + desplazamiento, tam_num_seg);
    desplazamiento += tam_num_seg;

    //leer segment_max_size
    int tam_segment_max_size = 0;
    memcpy(&tam_segment_max_size, buffer + desplazamiento, sizeof(int));
    desplazamiento += sizeof(int);
    memcpy(&segment_max_size, buffer + desplazamiento, tam_segment_max_size);
    desplazamiento += tam_segment_max_size;

    // Leer cantidad de segmentos
    free(tabla_segmentos);
    num_segmentos = n;
    tabla_segmentos = (n > 0) ? malloc(sizeof(t_segmento) * n) : NULL;

    if (n > 0 && tabla_segmentos != NULL) {
        for (int i = 0; i < n; i++) {
            int tam_seg = 0;
            memcpy(&tam_seg, buffer + desplazamiento, sizeof(int));
            desplazamiento += sizeof(int);
            memcpy(&tabla_segmentos[i], buffer + desplazamiento, sizeof(t_segmento));
            desplazamiento += tam_seg;
        }
    }

    free(buffer);
    log_debug(logger, "## PID: %u - Contexto recibido (PC: %u, segmentos: %d)",
              pid_en_ejecucion, los_registros_de_la_cpu->PC, num_segmentos);
}

void actualizar_contexto_en_km(void) {
    t_paquete* pkt = crear_paquete(ACTUALIZAR_CONTEXTO);
    agregar_int_a_paquete(pkt, (int)pid_en_ejecucion);
    agregar_a_paquete(pkt, los_registros_de_la_cpu, sizeof(t_registros_cpu));
    enviar_paquete(pkt, cpu_cliente_kernel_memory);
    eliminar_paquete(pkt);

    log_debug(logger, "## PID: %u - Contexto actualizado en KM (PC: %u)",
              pid_en_ejecucion, los_registros_de_la_cpu->PC);
}
