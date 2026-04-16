#include "main.h"

int main(int argc, char* argv[]) {
    inicializar_swap();

    //conexion a Kernel_memory
    swap_cliente_kernel_memory = crear_conexion(KERNEL_MEMORY_IP, KERNEL_MEMORY_PUERTO);
    log_info(logger, "## Conectado a Kernel Memory");

    //provisorio para checkpoint 1
     while (1) {
        sleep(1);
    }

    saludar("swap");
    
    //terminar programa
    liberar_conexion(swap_cliente_kernel_memory);
    terminar_programa(logger, config);
    return 0;
}
