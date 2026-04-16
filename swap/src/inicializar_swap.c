#include "inicializar_swap.h"
#include "swap_gestor.h"

void inicializar_swap(void)
{
    logger = iniciar_logger("./swap.log", "swap", LOG_LEVEL_DEBUG);
    config = iniciar_config("./swap.config");

    KERNEL_MEMORY_IP = config_get_string_value(config, "KERNEL_MEMORY_IP");
    KERNEL_MEMORY_PUERTO = config_get_string_value(config, "KERNEL_MEMORY_PUERTO");
    SWAP_FILE_PATH = config_get_string_value(config, "SWAP_FILE_PATH");
    SWAP_FILE_SIZE = config_get_int_value(config, "SWAP_FILE_SIZE");
    BLOCK_SIZE = config_get_int_value(config, "BLOCK_SIZE");

    log_info(logger, "## SWAP inicializado | Archivo: %s | Size: %d | Bloque: %d",
             SWAP_FILE_PATH, SWAP_FILE_SIZE, BLOCK_SIZE);
}