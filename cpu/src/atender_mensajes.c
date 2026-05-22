#include <utils/utils.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include "main.h"
#include "ciclo_cpu.h"

char* instruccion_a_decodificar = NULL;

int atender_kernel_memory(void) {
    int kernel_fd = cpu_cliente_kernel_memory;
    if (kernel_fd < 0) {
        log_error(logger, "No hay conexion con Kernel Memory");
        return -1;
    }

    int cod_op = recibir_operacion(kernel_fd);

    if (cod_op == -1) {
        log_error(logger, "Kernel Memory se desconecto");
        return -1;
    }

    if (cod_op != RESPUESTA_INSTRUCCION) {
        log_warning(logger, "Operacion inesperada de Kernel Memory: %d", cod_op);
        return -1;
    }

    int tamanio_buffer = 0;
    void* buffer = recibir_buffer(&tamanio_buffer, kernel_fd);
    if (buffer == NULL) {
        log_error(logger, "No se pudo recibir buffer de Kernel Memory");
        return -1;
    }

    int desplazamiento = 0;
    int tam_string = 0;
    memcpy(&tam_string, buffer + desplazamiento, sizeof(int));
    desplazamiento += sizeof(int);

    if (tam_string <= 0 || tam_string > 1024) {
        log_error(logger, "Tamaño de instruccion invalido recibido: %d", tam_string);
        free(buffer);
        return -1;
    }

    char* instruccion = malloc(tam_string + 1);
    memcpy(instruccion, buffer + desplazamiento, tam_string);
    instruccion[tam_string] = '\0';
    free(buffer);

    if (instruccion_a_decodificar != NULL) {
        free(instruccion_a_decodificar);
    }
    instruccion_a_decodificar = instruccion;

    log_debug(logger, "Instrucción recibida: %s", instruccion_a_decodificar);
    return 0;
}

int check_interrupt(void) {
    int op = 0;
    // Sin bloquear: chequeamos si hay un int completo disponible
    ssize_t n = recv(cpu_cliente_kernel_scheduler, &op, sizeof(int), MSG_DONTWAIT | MSG_PEEK);

    if (n != (ssize_t)sizeof(int)) {
        return 0;
    }

    if (op != INTERRUPCION_QUANTUM && op != INTERRUPCION_REQUEST) {
        return 0;
    }

    // Lo consumimos en serio
    if (recv(cpu_cliente_kernel_scheduler, &op, sizeof(int), MSG_WAITALL) != (ssize_t)sizeof(int)) {
        return 0;
    }

    int tamanio = 0;
    if (recv(cpu_cliente_kernel_scheduler, &tamanio, sizeof(int), MSG_WAITALL) > 0 && tamanio > 0) {
        void* descarte = malloc(tamanio);
        recv(cpu_cliente_kernel_scheduler, descarte, tamanio, MSG_WAITALL);
        free(descarte);
    }

    log_info(logger, "## Interrupción recibida");
    return 1;
}
