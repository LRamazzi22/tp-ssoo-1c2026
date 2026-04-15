#include <utils/utils.h>

t_log* logger;
t_config* config;

char* KERNEL_SCHEDULER_IP;
char* KERNEL_SCHEDULER_PUERTO;

int io_cliente_scheduler;

void inicializar_io(){
    logger = iniciar_logger("./io.log", "io", LOG_LEVEL_DEBUG);
    inicializar_config_io();
}

void inicializar_config_io(){
    config = iniciar_config("./io.config");

    KERNEL_SCHEDULER_IP = config_get_string_value(config, "KERNEL_SCHEDULER_IP");
    KERNEL_SCHEDULER_PUERTO = config_get_string_value(config, "KERNEL_SCHEDULER_PUERTO");
}

int main(int argc, char* argv[]) {
    inicializar_io();

    //conexion a kernel_scheduler
    io_cliente_scheduler = crear_conexion(KERNEL_SCHEDULER_IP, KERNEL_SCHEDULER_PUERTO);

    saludar("io");
    //terminar programa
    liberar_conexion(io_cliente_scheduler);
    terminar_programa(logger, config);
    
    return 0;
}
