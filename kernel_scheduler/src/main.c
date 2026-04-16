#include "main.h"

int main(int argc, char* argv[]) {

    inicializar_kernel_scheduler();

    //iniciar kernel_scheduler como server
    kernel_scheduler_server = iniciar_servidor(KERNEL_SCHEDULER_PUERTO, logger);

    //conectarse a kernel_memory
    scheduler_cliente_kernel_memory = crear_conexion(KERNEL_MEMORY_IP, KERNEL_MEMORY_PUERTO);
    log_info(logger, "## Conectado a Kernel Memory");

    //esperar conexiones de los otros modulos
    //conexion de CPU
    cpu_cliente = esperar_cliente(kernel_scheduler_server, logger, "## CPU Conectada");

    //conexion de IO
    io_cliente = esperar_cliente(kernel_scheduler_server, logger, "## IO Conectada");

    //hilos para atender mensajes de los modulos
    //CPU
    pthread_t hilo_cpu;
    pthread_create(&hilo_cpu, NULL, (void*)atender_cpu, NULL);
    pthread_detach(hilo_cpu);

    //IO
    pthread_t hilo_io;
    pthread_create(&hilo_io, NULL, (void*)atender_io, NULL);
    pthread_join(hilo_cpu, NULL);

    saludar("kernel_scheduler");

    //terminar programa
    liberar_conexion(io_cliente);
    liberar_conexion(cpu_cliente);
    liberar_conexion(scheduler_cliente_kernel_memory);
    liberar_conexion(kernel_scheduler_server);

    terminar_programa(logger, config);

    return 0;
}
