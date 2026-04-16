#include "atender_mensajes.h"
#include "scheduler_gestor.h"
 
void atender_cpu(void){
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
 
void atender_io(void){
    while (1) {
        log_info(logger, "Esperando mensajes de IO");
        int cod_op = recibir_operacion(io_cliente);
        switch (cod_op) {
            case -1:
                log_error(logger, "IO se desconecto");
                exit(EXIT_FAILURE); 
            default:
                log_warning(logger, "Operacion desconocida de IO");
                break;
        }
    }
}