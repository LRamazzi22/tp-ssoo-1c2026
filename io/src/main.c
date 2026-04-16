#include "main.h"

int main(int argc, char* argv[]) {
    inicializar_io();

    //conexion a kernel_scheduler
    io_cliente_scheduler = crear_conexion(KERNEL_SCHEDULER_IP, KERNEL_SCHEDULER_PUERTO);
    log_info(logger, "## Conectado a Kernel Scheduler");

    //provisorio para checkpoint 1
     while (1) {
        sleep(1);
    }

    saludar("io");
    //terminar programa
    liberar_conexion(io_cliente_scheduler);
    terminar_programa(logger, config);
    
    return 0;
}
