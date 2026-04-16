#include "inicializar_scheduler.h"
#include "scheduler_gestor.h"
 
void inicializar_kernel_scheduler(void)
{
    logger = iniciar_logger("./kernel_scheduler.log", "kernel_scheduler", LOG_LEVEL_DEBUG);
 
    config = iniciar_config("./kernel_scheduler.config");
 
    KERNEL_MEMORY_IP = config_get_string_value(config, "KERNEL_MEMORY_IP");
    KERNEL_MEMORY_PUERTO = config_get_string_value(config, "KERNEL_MEMORY_PUERTO");
    KERNEL_SCHEDULER_PUERTO = config_get_string_value(config, "KERNEL_SCHEDULER_PUERTO");
    PLANIFICATION_ALGORITHM = config_get_string_value(config, "PLANIFICATION_ALGORITHM");
    RR_QUANTUM = config_get_int_value(config, "RR_QUANTUM");
    SUSPENSION_TIMEOUT = config_get_int_value(config, "SUSPENSION_TIMEOUT");
 
    log_info(logger, "## Kernel Scheduler inicializado");
    log_info(logger, "## Algoritmo: %s | Quantum: %d ms", PLANIFICATION_ALGORITHM, RR_QUANTUM);
}