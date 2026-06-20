#include "conexiones.h"
#include "main.h"
#include <utils/utils.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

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
    ssize_t n = recv(cpu_cliente_kernel_scheduler, &op, sizeof(int), MSG_DONTWAIT | MSG_PEEK);

    if (n != (ssize_t)sizeof(int)) {
        return 0;
    }

    if (op != INTERRUPCION_QUANTUM && op != INTERRUPCION_REQUEST) {
        return 0;
    }

    int tipo_interrupcion = op;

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

    if (tipo_interrupcion == INTERRUPCION_QUANTUM)
        return 2; // fin de quantum
    return 1; // desalojo por prioridad
}

int leer_memoria_fisica(uint32_t dir_fisica, uint32_t tamanio, void* destino) {
    t_paquete* pkt = crear_paquete(LEER_MEMORIA);
    agregar_int_a_paquete(pkt, (int)pid_en_ejecucion);
    agregar_a_paquete(pkt, &dir_fisica, sizeof(uint32_t));
    agregar_a_paquete(pkt, &tamanio, sizeof(uint32_t));
    enviar_paquete(pkt, cpu_cliente_kernel_memory);
    eliminar_paquete(pkt);

    int cod_op = recibir_operacion(cpu_cliente_kernel_memory);
    if (cod_op != LEER_MEMORIA) {
        log_error(logger, "leer_memoria_fisica: respuesta inesperada %d", cod_op);
        return -1;
    }

    int tam_buf = 0;
    void* buf = recibir_buffer(&tam_buf, cpu_cliente_kernel_memory);
    if (buf == NULL || tam_buf < (int)tamanio) {
        log_error(logger, "leer_memoria_fisica: buffer invalido (tam=%d, esperado=%u)", tam_buf, tamanio);
        free(buf);
        return -1;
    }

    //memcpy(destino, buf, tamanio);

    int tam_dato = 0;
    memcpy(&tam_dato, buf, sizeof(int));
    memcpy(destino, buf + sizeof(int), tamanio);
    
    free(buf);

    log_debug(logger, "## PID: %u - MEM READ dir_fisica:%u tam:%u", pid_en_ejecucion, dir_fisica, tamanio);
    return 0;
}

int escribir_memoria_fisica(uint32_t dir_fisica, uint32_t tamanio, const void* origen) {
    t_paquete* pkt = crear_paquete(ESCRIBIR_MEMORIA);
    agregar_int_a_paquete(pkt, (int)pid_en_ejecucion);
    agregar_a_paquete(pkt, &dir_fisica, sizeof(uint32_t));
    agregar_a_paquete(pkt, &tamanio, sizeof(uint32_t));
    agregar_a_paquete(pkt, (void*)origen, tamanio);
    enviar_paquete(pkt, cpu_cliente_kernel_memory);
    eliminar_paquete(pkt);

    int cod_op = recibir_operacion(cpu_cliente_kernel_memory);
    if (cod_op != ESCRIBIR_MEMORIA) {
        log_error(logger, "escribir_memoria_fisica: respuesta inesperada %d", cod_op);
        return -1;
    }

    int tam_buf = 0;
    void* buf = recibir_buffer(&tam_buf, cpu_cliente_kernel_memory);
    free(buf);

    log_debug(logger, "## PID: %u - MEM WRITE dir_fisica:%u tam:%u", pid_en_ejecucion, dir_fisica, tamanio);
    return 0;
}