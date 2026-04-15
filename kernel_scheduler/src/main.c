#include <utils/utils.h>

t_config* config;
t_log* logger;

char* KERNEL_MEMORY_IP;
char* KERNEL_MEMORY_PUERTO;
char* KERNEL_SCHEDULER_PUERTO;

int kernel_scheduler_server;
int scheduler_cliente_kernel_memory;
int cpu_cliente;
int io_cliente;

void inicializar_kernel_scheduler(){
    logger = iniciar_logger("./kernel_scheduler.log", "kernel_scheduler", LOG_LEVEL_DEBUG);
    inicializar_config_kernel_scheduler();
}

void inicializar_config_kernel_scheduler(){
    config = iniciar_config("./kernel_scheduler.config");

    KERNEL_MEMORY_IP = config_get_string_value(config, "KERNEL_MEMORY_IP");
    KERNEL_MEMORY_PUERTO = config_get_string_value(config, "KERNEL_MEMORY_PUERTO");
    KERNEL_SCHEDULER_PUERTO = config_get_string_value(config, "KERNEL_SCHEDULER_PUERTO");
}

int main(int argc, char* argv[]) {

    inicializar_kernel_scheduler();

    //iniciar kernel_scheduler como server
    kernel_scheduler_server = iniciar_servidor(KERNEL_SCHEDULER_PUERTO, logger);

    //conectarse a kernel_memory
    scheduler_cliente_kernel_memory = crear_conexion(KERNEL_MEMORY_IP, KERNEL_MEMORY_PUERTO);

    //esperar conexiones de los otros modulos
    //conexion de CPU
    cpu_cliente = esperar_cliente(kernel_scheduler_server, logger, "CPU conectado");

    //conexion de IO
    io_cliente = esperar_cliente(kernel_scheduler_server, logger, "IO conectado");

    saludar("kernel_scheduler");

    //terminar programa
    liberar_conexion(io_cliente);
    liberar_conexion(cpu_cliente);
    liberar_conexion(scheduler_cliente_kernel_memory);
    liberar_conexion(kernel_scheduler_server);

    terminar_programa(logger, config);

    return 0;
}
