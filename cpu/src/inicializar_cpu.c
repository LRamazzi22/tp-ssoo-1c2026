#include "inicializar_cpu.h"
#include "cpu_gestor.h"
 
void inicializar_cpu(){
    logger = iniciar_logger("./cpu.log", "cpu", LOG_LEVEL_DEBUG);

    config = iniciar_config("./cpu.config");
 
    KERNEL_SCHEDULER_IP = config_get_string_value(config, "KERNEL_SCHEDULER_IP");
    KERNEL_SCHEDULER_PUERTO = config_get_string_value(config, "KERNEL_SCHEDULER_PUERTO");
    KERNEL_MEMORY_IP = config_get_string_value(config, "KERNEL_MEMORY_IP");
    KERNEL_MEMORY_PUERTO = config_get_string_value(config, "KERNEL_MEMORY_PUERTO");
    MEMORY_STICK_IP = config_get_string_value(config, "MEMORY_STICK_IP");
    MEMORY_STICK_PUERTO = config_get_string_value(config, "MEMORY_STICK_PUERTO");
 
    log_info(logger, "## CPU inicializada");
}