#include <utils/utils.h>

t_log* logger;
t_config* config;

char* KERNEL_MEMORY_IP;
char* KERNEL_MEMORY_PUERTO;

int swap_cliente_kernel_memory;

void inicializar_swap(){
    logger = iniciar_logger("./swap.log", "swap", LOG_LEVEL_DEBUG);
    inicializar_config_swap();
}

void inicializar_config_swap(){
    config = iniciar_config("./swap.config");

    KERNEL_MEMORY_IP = config_get_string_value(config, "KERNEL_MEMORY_IP");
    KERNEL_MEMORY_PUERTO = config_get_string_value(config, "KERNEL_MEMORY_PUERTO");
}

int main(int argc, char* argv[]) {
    inicializar_swap();

    //conexion a Kernel_memory
    swap_cliente_kernel_memory = crear_conexion(KERNEL_MEMORY_IP, KERNEL_MEMORY_PUERTO);

    saludar("swap");
    
    //terminar programa
    liberar_conexion(swap_cliente_kernel_memory);
    terminar_programa(logger, config);
    return 0;
}
