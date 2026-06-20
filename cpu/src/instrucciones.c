#include "instrucciones.h"
#include "registros.h"
#include "main.h"

void set(char* nombre_registro, int num) {
    if (strcmp(nombre_registro, "PC") == 0) {
        los_registros_de_la_cpu->PC = num - 1;
        return;
    }
    escribir_registro_uint32(nombre_registro, (uint32_t)num);
}

void sum(char* nombre_registro_destino, char* nombre_registro_origen) {
    uint32_t origen = 0;
    if (!leer_registro_uint32(nombre_registro_origen, &origen)) {
        log_error(logger, "SUM: registro origen no valido [%s]", nombre_registro_origen);
        return;
    }

    uint32_t destino = 0;
    if (!leer_registro_uint32(nombre_registro_destino, &destino)) {
        log_error(logger, "SUM: registro destino no valido [%s]", nombre_registro_destino);
        return;
    }

    int tamano_destino = 0;
    void* registro_destino = apuntar_a_registro(nombre_registro_destino, &tamano_destino);

    if (tamano_destino == 8) {
        uint8_t* reg = (uint8_t*)registro_destino;
        *reg = (uint8_t)(*reg + (uint8_t)origen);
    } else if (tamano_destino == 32) {
        uint32_t* reg = (uint32_t*)registro_destino;
        *reg += origen;
    }
    uint32_t resultado_final = 0;
    leer_registro_uint32(nombre_registro_destino, &resultado_final);
    log_debug(logger, "SUM %s + %s = %u", nombre_registro_destino, nombre_registro_origen, resultado_final);
}

void sub(char* nombre_registro_destino, char* nombre_registro_origen) {
    uint32_t origen = 0;
    if (!leer_registro_uint32(nombre_registro_origen, &origen)) {
        log_error(logger, "SUB: registro origen no valido [%s]", nombre_registro_origen);
        return;
    }

    int tamano_destino = 0;
    void* registro_destino = apuntar_a_registro(nombre_registro_destino, &tamano_destino);
    if (registro_destino == NULL) {
        log_error(logger, "SUB: registro destino no valido [%s]", nombre_registro_destino);
        return;
    }

    if (tamano_destino == 8) {
        uint8_t* reg = (uint8_t*)registro_destino;
        *reg = (uint8_t)(*reg - (uint8_t)origen);
    } else if (tamano_destino == 32) {
        uint32_t* reg = (uint32_t*)registro_destino;
        *reg -= origen;
    }
}

void jnz(char* nombre_registro, int nuevo_pc) {
    uint32_t contenido = 0;
    if (!leer_registro_uint32(nombre_registro, &contenido)) {
        log_error(logger, "JNZ: registro no valido [%s]", nombre_registro);
        return;
    }

    if (contenido != 0) {
        los_registros_de_la_cpu->PC = (uint32_t)(nuevo_pc - 1);
    }
}
