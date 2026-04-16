#include "inicializar_io.h"
#include "io_gestor.h"
 
void inicializar_io(){
    logger = iniciar_logger("./io.log", "io", LOG_LEVEL_DEBUG);

    config = iniciar_config("./io.config");
 
    KERNEL_SCHEDULER_IP     = config_get_string_value(config, "KERNEL_SCHEDULER_IP");
    KERNEL_SCHEDULER_PUERTO = config_get_string_value(config, "KERNEL_SCHEDULER_PUERTO");
 
    log_info(logger, "## IO inicializada");
}