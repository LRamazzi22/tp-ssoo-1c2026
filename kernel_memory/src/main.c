#include "main.h"

int main(int argc, char* argv[]) {
    inicializar_kernel_memory();

    //se inicia kernel_memory como servidor
    kernel_memory_server = iniciar_servidor(KERNEL_MEMORY_PUERTO, logger);

    //esperar conexiones de los clientes
    // conexion kernel_scheduler
    scheduler_cliente = esperar_cliente(kernel_memory_server, logger, "## Kernel Scheduler Conectado");

    //conexion memory_stick
    memory_stick_cliente = esperar_cliente(kernel_memory_server, logger,  "## Memory Stick Conectado");

    //conexion de cpu
    cpu_cliente = esperar_cliente(kernel_memory_server, logger, "## CPU Conectada");

    //conexion swap
    swap_cliente = esperar_cliente(kernel_memory_server, logger, "## SWAP Conectado");


    //hago un hilo para atender los mensajes de cada modulo
    // scheduler
    pthread_t hilo_scheduler;
    pthread_create(&hilo_scheduler, NULL, (void*)atender_kernel_scheduler, NULL);
    pthread_detach(hilo_scheduler);

    //memory_stick
    pthread_t hilo_memory_stick;
    pthread_create(&hilo_memory_stick, NULL, (void*)atender_memory_stick, NULL);
    pthread_detach(hilo_memory_stick);

    //cpu
    pthread_t hilo_cpu;
    pthread_create(&hilo_cpu, NULL, (void*)atender_cpu, NULL);
    pthread_detach(hilo_cpu);

    //swap
    pthread_t hilo_swap;
    pthread_create(&hilo_swap, NULL, (void *)atender_swap, NULL);
    pthread_join(hilo_swap, NULL);


    //funcion saludar desde el modulo
    saludar("kernel_memory");


    //terminar programa
    liberar_conexion(swap_cliente);
    liberar_conexion(cpu_cliente);
    liberar_conexion(memory_stick_cliente);
    liberar_conexion(scheduler_cliente);

    liberar_conexion(kernel_memory_server);

    log_info(logger, "TERMINA KERNEL MEMORY COMO SERVIDOR");
    terminar_programa(logger, config);
    return 0;
}
