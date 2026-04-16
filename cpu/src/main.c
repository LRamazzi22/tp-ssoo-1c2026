#include "main.h"

int main(int argc, char* argv[]) {

    inicializar_cpu();

    //conexiones al resto de los modulos
    //conexion a kernel_memory
    cpu_cliente_kernel_memory = crear_conexion(KERNEL_MEMORY_IP,KERNEL_MEMORY_PUERTO);
    log_info(logger, "## Conectado a Kernel Memory");

    //conexion a kernel_scheduler
    cpu_cliente_scheduler = crear_conexion(KERNEL_SCHEDULER_IP, KERNEL_SCHEDULER_PUERTO);
    log_info(logger, "## Conectado a Kernel Scheduler");

    //conexion a memory_stick
    cpu_cliente_memory_stick = crear_conexion(MEMORY_STICK_IP, MEMORY_STICK_PUERTO);
    log_info(logger, "## Conectado a Memory Stick");

    saludar("cpu");

    //provisorio para checkpoint 1
     while (1) {
        sleep(1);
    }
    
    //terminar programa
    liberar_conexion(cpu_cliente_memory_stick);
    liberar_conexion(cpu_cliente_scheduler);
    liberar_conexion(cpu_cliente_kernel_memory);

    terminar_programa(logger, config);
    
    return 0;
}
