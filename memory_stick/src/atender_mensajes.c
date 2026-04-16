#include "atender_mensajes.h"
#include "memory_stick_gestor.h"
 
void atender_cpu(void){
    while (1) {
        log_info(logger, "## Memory Stick esperando pedido de CPU");
        int cod_op = recibir_operacion(cpu_cliente);

        switch (cod_op) {
            case -1:
                log_error(logger, "CPU se desconecto");
                exit(EXIT_FAILURE);
 
            default:
                log_warning(logger,
                    "Operacion desconocida de CPU: %d", cod_op);
                break;
        }
    }
}