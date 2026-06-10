#include "syscalls.h"
#include "contexto.h"
#include "main.h"
#include <utils/utils.h>
#include <string.h>

void devolver_proceso_al_ks(int motivo, const char* nombre, const char* arg1, const char* arg2) {
    actualizar_contexto_en_km();

    t_paquete* pkt = crear_paquete(DEVOLVER_PROCESO);
    agregar_int_a_paquete(pkt, (int)pid_en_ejecucion);
    agregar_int_a_paquete(pkt, motivo);
    if (nombre && nombre[0] != '\0')
        agregar_a_paquete(pkt, (void*)nombre, strlen(nombre) + 1);
    if (arg1 && arg1[0] != '\0')
        agregar_a_paquete(pkt, (void*)arg1, strlen(arg1) + 1);
    if (arg2 && arg2[0] != '\0')
        agregar_a_paquete(pkt, (void*)arg2, strlen(arg2) + 1);
    enviar_paquete(pkt, cpu_cliente_kernel_scheduler);
    eliminar_paquete(pkt);
}
