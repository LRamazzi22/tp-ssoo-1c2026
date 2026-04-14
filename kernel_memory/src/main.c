#include <utils/utils.h>

t_config* config;
char* KERNEL_MEMORY_PUERTO;
t_log* logger;

int kernel_memory_server;
int scheduler_cliente;

void inicializar_kernel_memory(){
    logger = iniciar_logger("./kernel_memory.log", "kernel_memory", LOG_LEVEL_DEBUG);
    inicializar_config_kernel_memory();
}

void inicializar_config_kernel_memory(){
    config = iniciar_config("./kernel_memory.config");

    KERNEL_MEMORY_PUERTO = config_get_string_value(config, "KERNEL_MEMORY_PUERTO");
}

int main(int argc, char* argv[]) {
    inicializar_kernel_memory();

    //se inicia kernel_memory como servidor
    kernel_memory_server = iniciar_servidor(KERNEL_MEMORY_PUERTO, logger);
    log_info(logger, "%s",KERNEL_MEMORY_PUERTO);

    //esperar conexiones de los clientes
    // conexion kernel_scheduler
    scheduler_cliente = esperar_cliente(kernel_memory_server, logger, "Kernel Scheduler conectado");

    //conexion memory_stick

    //conexion swap


    //funcion saludar desde el modulo
    saludar("kernel_memory");


    //terminar programa
    liberar_conexion(scheduler_cliente);


    
    liberar_conexion(kernel_memory_server);

    terminar_programa(logger, config);
    return 0;
}
