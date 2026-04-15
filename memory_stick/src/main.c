#include <utils/utils.h>

t_log* logger;
t_config* config;

char* KERNEL_MEMORY_IP;
char* KERNEL_MEMORY_PUERTO;
char* MEMORY_STICK_PUERTO;

int memory_stick_server;
int memory_stick_cliente_kernel_memory;
int cpu_cliente;

void inicializar_memory_stick(){
    logger = iniciar_logger("./memory_stick.log", "memory_stick", LOG_LEVEL_DEBUG);
    inicializar_config_memory_stick();
}

void inicializar_config_memory_stick(){
    config = iniciar_config("./memory_stick.config");

    KERNEL_MEMORY_IP = config_get_string_value(config, "KERNEL_MEMORY_IP");
    KERNEL_MEMORY_PUERTO = config_get_string_value(config, "KERNEL_MEMORY_PUERTO");
    MEMORY_STICK_PUERTO = config_get_string_value(config, "MEMORY_STICK_PUERTO");
}

int main(int argc, char* argv[]) {

    inicializar_memory_stick();

    //iniciar memory_stick como server
    memory_stick_server = iniciar_servidor(MEMORY_STICK_PUERTO, logger);

    //conexion a kernel_memory
    memory_stick_cliente_kernel_memory = crear_conexion(KERNEL_MEMORY_IP, KERNEL_MEMORY_PUERTO);

    //espera conexion de otros modulos
    //conexion de CPU
    cpu_cliente = esperar_cliente(memory_stick_server, logger, "CPU conectado");

    saludar("memory_stick");

    //terminar programa
    liberar_conexion(cpu_cliente);
    liberar_conexion(memory_stick_cliente_kernel_memory);
    liberar_conexion(memory_stick_server);

    terminar_programa(logger, config);
    return 0;
}
