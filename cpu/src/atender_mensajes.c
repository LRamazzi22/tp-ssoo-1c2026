#include <utils/utils.h>


void atender_kernel_memory(){
    log_info(logger, "Esperando mensajes de Kernel Memory");
    t_buffer* buffer;
    int cod_op = recibir_operacion(cpu_cliente_kernel_memory);
    switch(cod_op){
        case PEDIR_INSTRUCCION
            buffer = recibir_buffer(cpu_cliente_kernel_memory);
            char* instruccion = extraer_string_buffer(buffer, logger);
            free(instruccion_a_decodificar);
            instruccion_a_decodificar = malloc(strlen(instruccion)+1);
		    strcpy(instruccion_a_decodificar,instruccion);
		    free(instruccion);
		    break;
        case -1:
			log_error(logger, "Kernel Memory se desconecto");
			exit(EXIT_FAILURE);
		default:
			log_warning(logger,"Operacion desconocida. No quieras meter la pata");
			break;
    }
}