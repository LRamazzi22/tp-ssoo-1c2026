#include <utils/utils.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "main.h"
#include "ciclo_cpu.h"


void atender_kernel_memory(){
    log_info(logger, "Esperando mensajes de Kernel Memory");
    int kernel_fd = cpu_cliente_kernel_memory;
    int cod_op = recibir_operacion(kernel_fd);
    switch(cod_op){
        case PEDIR_INSTRUCCION: {
            int tamanio_buffer = 0;
            void* buffer = recibir_buffer(&tamanio_buffer, kernel_fd);
            if (buffer == NULL) {
                log_error(logger, "No se pudo recibir buffer de Kernel Memory");
                exit(EXIT_FAILURE);
            }

            int tamanio_string = 0;
            memcpy(&tamanio_string, buffer, sizeof(int));
            if (tamanio_string <= 0) {
                free(buffer);
                log_error(logger, "Buffer de instruccion invalido");
                exit(EXIT_FAILURE);
            }

            char* instruccion = malloc(tamanio_string + 1);
            if (instruccion == NULL) {
                free(buffer);
                log_error(logger, "Error de memoria al extraer instruccion");
                exit(EXIT_FAILURE);
            }

            memcpy(instruccion, buffer + sizeof(int), tamanio_string);
            instruccion[tamanio_string] = '\0';
            free(buffer);
            instruccion_a_decodificar = instruccion;
            break;
        }
        case -1:
			log_error(logger, "Kernel Memory se desconecto");
			exit(EXIT_FAILURE);
		default:
			log_warning(logger,"Operacion desconocida. No quieras meter la pata");
			break;
    }
}