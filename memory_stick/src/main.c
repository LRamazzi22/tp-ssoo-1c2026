#include "main.h"

int main(int argc, char* argv[]) {

    inicializar_memory_stick();

    //iniciar memory_stick como server
    memory_stick_server = iniciar_servidor(MEMORY_STICK_PUERTO, logger);

    //conexion a kernel_memory
    memory_stick_cliente_kernel_memory = crear_conexion(KERNEL_MEMORY_IP, KERNEL_MEMORY_PUERTO);
    log_info(logger, "## Conectado a Kernel Memory");

    //espera conexion de otros modulos
    //conexion de CPU
    cpu_cliente = esperar_cliente(memory_stick_server, logger, "## CPU Conectada");

    atender_cpu();

    saludar("memory_stick");

    //terminar programa
    liberar_conexion(cpu_cliente);
    liberar_conexion(memory_stick_cliente_kernel_memory);
    liberar_conexion(memory_stick_server);

    terminar_programa(logger, config);
    return 0;
}
