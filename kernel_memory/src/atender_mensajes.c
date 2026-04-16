#include "atender_mensajes.h"
#include "kernel_memory_gestor.h"
#include <utils/utils.h>

void atender_kernel_scheduler(void) {
    while (1) {
        log_info(logger, "Esperando mensajes de Kernel Scheduler");
        int cod_op = recibir_operacion(scheduler_cliente);
        switch (cod_op) {
            case -1:
                log_error(logger, "Kernel Scheduler se desconecto");
                exit(EXIT_FAILURE);
            default:
                log_warning(logger, "Operacion desconocida del Scheduler");
                break;
        }
    }
}

void atender_memory_stick(void) {
    while (1) {
        log_info(logger, "Esperando mensajes de Memory Stick");
        int cod_op = recibir_operacion(memory_stick_cliente);
        switch (cod_op) {
            case -1:
                log_error(logger, "Memory Stick se desconecto");
                exit(EXIT_FAILURE);
            default:
                log_warning(logger, "Operacion desconocida del Memory Stick");
                break;
        }
    }
}

void atender_cpu(void) {
    while (1) {
        log_info(logger, "Esperando mensajes de CPU");
        int cod_op = recibir_operacion(cpu_cliente);
        switch (cod_op) {
            case -1:
                log_error(logger, "CPU se desconecto");
                exit(EXIT_FAILURE);
            default:
                log_warning(logger, "Operacion desconocida de CPU");
                break;
        }
    }
}

void atender_swap(void) {
    while (1) {
        log_info(logger, "Esperando mensajes de SWAP");
        int cod_op = recibir_operacion(swap_cliente);
        switch (cod_op) {
            case -1:
                log_error(logger, "SWAP se desconecto");
                exit(EXIT_FAILURE);
            default:
                log_warning(logger, "Operacion desconocida de SWAP");
                break;
        }
    }
}