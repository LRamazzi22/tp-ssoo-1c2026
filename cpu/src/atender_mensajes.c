#include <utils/utils.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "main.h"
#include "ciclo_cpu.h"

char* instruccion_a_decodificar = NULL;

void atender_kernel_memory(){
    log_info(logger, "Esperando mensajes de Kernel Memory");
    int kernel_fd = cpu_cliente_kernel_memory;
    int cod_op = recibir_operacion(kernel_fd);
    
    switch(cod_op){
        case RESPUESTA_INSTRUCCION: {
            int tamanio_buffer = 0;
            void* buffer = recibir_buffer(&tamanio_buffer, kernel_fd);
            if (buffer == NULL) {
                log_error(logger, "No se pudo recibir buffer");
                exit(EXIT_FAILURE);
            }
        
            log_debug(logger, "Buffer recibido - tamanio: %d", tamanio_buffer);
        
            int desplazamiento = 0;
            
            // Leer tamaño de la instrucción
            int tam_string = 0;
            memcpy(&tam_string, buffer + desplazamiento, sizeof(int));
            desplazamiento += sizeof(int);
            
            log_debug(logger, "tam_string leido: %d", tam_string);
            
            if (tam_string <= 0 || tam_string > 256) {
                log_error(logger, "tam_string invalido: %d", tam_string);
                free(buffer);
                exit(EXIT_FAILURE);
            }
            
            // Leer la instrucción
            char* instruccion = malloc(tam_string + 1);
            memcpy(instruccion, buffer + desplazamiento, tam_string);
            instruccion[tam_string] = '\0';
            
            free(buffer);
            
            if (instruccion_a_decodificar != NULL) free(instruccion_a_decodificar);
            instruccion_a_decodificar = instruccion;
            
            log_info(logger, "Instrucción recibida: '%s'", instruccion_a_decodificar);
            break;
        }
        
        case -1: {
            log_error(logger, "Kernel Memory se desconecto");
            exit(EXIT_FAILURE);
        }
        
        default: {
            log_warning(logger, "Operacion desconocida: %d. No quieras meter la pata", cod_op);
            break;
        }
    }
}
 
/**
 * Devuelve 1 si el KS mando una interrupcion para el PID actual, 0 si no.
 * Usa MSG_DONTWAIT para no bloquear: si no hay nada, retorna 0 inmediatamente.
 */
int check_interrupt(void) {
    int op;
    ssize_t n = recv(cpu_cliente_kernel_scheduler, &op, sizeof(int), MSG_DONTWAIT);
    
    if (n <= 0) {
        return 0;   /* no habia nada o conexion cerrada */
    }
    
    /* op deberia ser el codigo de INTERRUPCION definido en el protocolo */
    if (op == INTERRUPCION_QUANTUM)
    { // O el code_op que uses
        log_info(logger, "## Interrupción recibida");
        return 1;
    }
    return 0;
}