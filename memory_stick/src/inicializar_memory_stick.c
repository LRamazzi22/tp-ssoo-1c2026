#include "inicializar_memory_stick.h"
#include "memory_stick_gestor.h"
 
void inicializar_memory_stick()
{
    logger = iniciar_logger("./memory_stick.log", "memory_stick", LOG_LEVEL_DEBUG);

    config = iniciar_config("./memory_stick.config");
 
    KERNEL_MEMORY_IP     = config_get_string_value(config, "KERNEL_MEMORY_IP");
    KERNEL_MEMORY_PUERTO = config_get_string_value(config, "KERNEL_MEMORY_PUERTO");
    MEMORY_STICK_PUERTO  = config_get_string_value(config, "MEMORY_STICK_PUERTO");
    MEMORY_DELAY         = config_get_int_value(config, "MEMORY_DELAY");
 
    log_info(logger, "## Memory Stick inicializado");
}