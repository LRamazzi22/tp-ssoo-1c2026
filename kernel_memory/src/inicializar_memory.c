#include "inicializar_memory.h"
#include "kernel_memory_gestor.h"

void inicializar_kernel_memory(){
    logger = iniciar_logger("./kernel_memory.log", "kernel_memory", LOG_LEVEL_DEBUG);

    config = iniciar_config("./kernel_memory.config");
 
    KERNEL_MEMORY_PUERTO = config_get_string_value(config,"KERNEL_MEMORY_PUERTO");
    SEGMENT_MAX_SIZE = config_get_int_value(config, "SEGMENT_MAX_SIZE");
    INSTRUCTION_DELAY= config_get_int_value(config, "INSTRUCTION_DELAY");
    COMPACTION_DELAY = config_get_int_value(config, "COMPACTION_DELAY");
    ALLOCATION_STRATEGY = config_get_string_value(config, "ALLOCATION_STRATEGY");
    SCRIPTS_BASEPATH = config_get_string_value(config, "SCRIPTS_BASEPATH");
 
    log_info(logger, "## Kernel Memory inicializado");
    log_info(logger, "## Puerto: %s | Segmento max: %d | Estrategia: %s",
             KERNEL_MEMORY_PUERTO, SEGMENT_MAX_SIZE, ALLOCATION_STRATEGY);
}