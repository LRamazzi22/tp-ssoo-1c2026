#include <utils/utils.h>

t_log* logger;
t_config* config;

char* KERNEL_SCHEDULER_IP;
char* KERNEL_SCHEDULER_PUERTO;
char* KERNEL_MEMORY_IP;
char* KERNEL_MEMORY_PUERTO;
char* MEMORY_STICK_IP;
char* MEMORY_STICK_PUERTO;

int cpu_cliente_kernel_memory;
int cpu_cliente_scheduler;
int cpu_cliente_memory_stick;

void inicializar_cpu(){
    logger = iniciar_logger("./cpu.log", "cpu", LOG_LEVEL_DEBUG);
    inicializar_config_cpu();
}

void inicializar_config_cpu(){
    config = iniciar_config("./cpu.config");

    KERNEL_SCHEDULER_IP = config_get_string_value(config, "KERNEL_SCHEDULER_IP");
    KERNEL_SCHEDULER_PUERTO = config_get_string_value(config, "KERNEL_SCHEDULER_PUERTO");
    KERNEL_MEMORY_IP = config_get_string_value(config, "KERNEL_MEMORY_IP");
    KERNEL_MEMORY_PUERTO = config_get_string_value(config, "KERNEL_MEMORY_PUERTO");
    MEMORY_STICK_IP = config_get_string_value(config, "MEMORY_STICK_IP");
    MEMORY_STICK_PUERTO = config_get_string_value(config, "MEMORY_STICK_PUERTO");
}

int main(int argc, char* argv[]) {

    inicializar_cpu();

    //conexiones al resto de los modulos
    //conexion a kernel_memory
    cpu_cliente_kernel_memory = crear_conexion(KERNEL_MEMORY_IP,KERNEL_MEMORY_PUERTO);

    //conexion a kernel_scheduler
    cpu_cliente_scheduler = crear_conexion(KERNEL_SCHEDULER_IP, KERNEL_SCHEDULER_PUERTO);

    //conexion a memory_stick
    cpu_cliente_memory_stick = crear_conexion(MEMORY_STICK_IP, MEMORY_STICK_PUERTO);

    saludar("cpu");
    
    //terminar programa
    liberar_conexion(cpu_cliente_memory_stick);
    liberar_conexion(cpu_cliente_scheduler);
    liberar_conexion(cpu_cliente_kernel_memory);

    terminar_programa(logger, config);
    
    return 0;
}
