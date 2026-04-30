#include <ciclo_cpu.h>
#include "main.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define SEGUIR_EJECUTANDO 0
#define SIN_MEMORIA 1

static t_registros_cpu registros_cpu = {0};
static t_registros_cpu* los_registros_de_la_cpu = &registros_cpu;
uint32_t pid_en_ejecucion = 0;

static void liberar_string_array(char** array) {
    if (!array) {
        return;
    }

    for (int i = 0; array[i] != NULL; i++) {
        free(array[i]);
    }
    free(array);
}

static void* apuntar_a_registro(const char* nombre_registro, int* tamano) {
    if (strcmp(nombre_registro, "AX") == 0) {
        *tamano = 8;
        return &los_registros_de_la_cpu->AX;
    }
    if (strcmp(nombre_registro, "BX") == 0) {
        *tamano = 8;
        return &los_registros_de_la_cpu->BX;
    }
    if (strcmp(nombre_registro, "CX") == 0) {
        *tamano = 8;
        return &los_registros_de_la_cpu->CX;
    }
    if (strcmp(nombre_registro, "DX") == 0) {
        *tamano = 8;
        return &los_registros_de_la_cpu->DX;
    }
    if (strcmp(nombre_registro, "EAX") == 0) {
        *tamano = 32;
        return &los_registros_de_la_cpu->EAX;
    }
    if (strcmp(nombre_registro, "EBX") == 0) {
        *tamano = 32;
        return &los_registros_de_la_cpu->EBX;
    }
    if (strcmp(nombre_registro, "ECX") == 0) {
        *tamano = 32;
        return &los_registros_de_la_cpu->ECX;
    }
    if (strcmp(nombre_registro, "EDX") == 0) {
        *tamano = 32;
        return &los_registros_de_la_cpu->EDX;
    }
    if (strcmp(nombre_registro, "SI") == 0) {
        *tamano = 32;
        return &los_registros_de_la_cpu->SI;
    }
    if (strcmp(nombre_registro, "DI") == 0) {
        *tamano = 32;
        return &los_registros_de_la_cpu->DI;
    }
    if (strcmp(nombre_registro, "PC") == 0) {
        *tamano = 32;
        return &los_registros_de_la_cpu->PC;
    }

    return NULL;
}

static bool leer_registro_uint32(const char* nombre_registro, uint32_t* valor) {
    int tamano = 0;
    void* registro = apuntar_a_registro(nombre_registro, &tamano);
    if (registro == NULL) {
        return false;
    }

    if (tamano == 8) {
        *valor = *((uint8_t*)registro);
    } else if (tamano == 32) {
        *valor = *((uint32_t*)registro);
    } else {
        return false;
    }

    return true;
}

static bool escribir_registro_uint32(const char* nombre_registro, uint32_t valor) {
    int tamano = 0;
    void* registro = apuntar_a_registro(nombre_registro, &tamano);
    if (registro == NULL) {
        return false;
    }

    if (tamano == 8) {
        *((uint8_t*)registro) = (uint8_t)valor;
    } else if (tamano == 32) {
        *((uint32_t*)registro) = valor;
    } else {
        return false;
    }

    return true;
}

void fetch(int programCounter){
    t_paquete* paquete = crear_paquete(PEDIR_INSTRUCCION);
    agregar_int_a_paquete(paquete, pid_en_ejecucion);
    agregar_int_a_paquete(paquete, programCounter);
    if (cpu_cliente_kernel_memory >= 0) {
        enviar_paquete(paquete, cpu_cliente_kernel_memory);
    } else {
        log_warning(logger, "FETCH: no hay conexion a Kernel Memory");
    }
    eliminar_paquete(paquete);
    log_info(logger, "## PID: %u - FETCH - Program Counter: %d", pid_en_ejecucion, programCounter);
}

int decode(){
    if (instruccion_a_decodificar == NULL) {
        log_error(logger, "Decode: instruccion en blanco");
        return -1;
    }

    char** instruccion_separada = string_split(instruccion_a_decodificar, " ");
    if (instruccion_separada == NULL || instruccion_separada[0] == NULL) {
        log_error(logger, "Decode: instruccion invalida");
        liberar_string_array(instruccion_separada);
        return -1;
    }

    int codigo = -1;

    if      (!strcmp(instruccion_separada[0], "NOOP"))         codigo = NOOP;
    else if (!strcmp(instruccion_separada[0], "SET"))          codigo = SET;
    else if (!strcmp(instruccion_separada[0], "SUM"))          codigo = SUM;
    else if (!strcmp(instruccion_separada[0], "SUB"))          codigo = SUB;
    else if (!strcmp(instruccion_separada[0], "JNZ"))          codigo = JNZ;
    else if (!strcmp(instruccion_separada[0], "MOV_IN"))       codigo = MOV_IN;
    else if (!strcmp(instruccion_separada[0], "MOV_OUT"))      codigo = MOV_OUT;
    else if (!strcmp(instruccion_separada[0], "COPY_MEM"))     codigo = COPY_MEM;
    else if (!strcmp(instruccion_separada[0], "MUTEX_CREATE")) codigo = MUTEX_CREATE;
    else if (!strcmp(instruccion_separada[0], "MUTEX_LOCK"))   codigo = MUTEX_LOCK;
    else if (!strcmp(instruccion_separada[0], "MUTEX_UNLOCK")) codigo = MUTEX_UNLOCK;
    else if (!strcmp(instruccion_separada[0], "MEM_ALLOC"))    codigo = MEM_ALLOC;
    else if (!strcmp(instruccion_separada[0], "MEM_FREE"))     codigo = MEM_FREE;
    else if (!strcmp(instruccion_separada[0], "SLEEP"))        codigo = SLEEP;
    else if (!strcmp(instruccion_separada[0], "STDOUT"))       codigo = STDOUT;
    else if (!strcmp(instruccion_separada[0], "STDIN"))        codigo = STDIN;
    else if (!strcmp(instruccion_separada[0], "INIT_PROC"))    codigo = INIT_PROC;
    else if (!strcmp(instruccion_separada[0], "EXIT"))         codigo = EXIT_PROC;
    else {
        log_error(logger, "Decode: Comando no reconocido: %s", instruccion_separada[0]);
    }

    liberar_string_array(instruccion_separada);
    return codigo;
}

int ejecutar_instruccion (int codigo_instruccion) {
    
    char** instruccion_separada = string_split(instruccion_a_decodificar, " ");
    if (instruccion_separada == NULL || instruccion_separada[0] == NULL) {
        log_error(logger, "Execute: instruccion invalida");
        liberar_string_array(instruccion_separada);
        return -1;
    }

    int resultado = SEGUIR_EJECUTANDO;

    switch (codigo_instruccion) {
        case NOOP:
            log_info(logger, "## PID: %u - Ejecutando: NOOP -", pid_en_ejecucion);
            resultado = SEGUIR_EJECUTANDO;
            break;

        case SET: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) {
                log_error(logger, "SET: parametros insuficientes");
                resultado = -1;
                break;
            }
            int numero = atoi(instruccion_separada[2]);
            set(instruccion_separada[1], numero);
            log_info(logger, "## PID: %u - Ejecutando: SET - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            resultado = SEGUIR_EJECUTANDO;
            break;
        }

        case SUM:
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) {
                log_error(logger, "SUM: parametros insuficientes");
                resultado = -1;
                break;
            }
            sum(instruccion_separada[1], instruccion_separada[2]);
            log_info(logger, "## PID: %u - Ejecutando: SUM - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            resultado = SEGUIR_EJECUTANDO;
            break;

        case SUB:
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) {
                log_error(logger, "SUB: parametros insuficientes");
                resultado = -1;
                break;
            }
            sub(instruccion_separada[1], instruccion_separada[2]);
            log_info(logger, "## PID: %u - Ejecutando: SUB - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            resultado = SEGUIR_EJECUTANDO;
            break;

        case JNZ: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) {
                log_error(logger, "JNZ: parametros insuficientes");
                resultado = -1;
                break;
            }
            int nuevo_pc = atoi(instruccion_separada[2]);
            jnz(instruccion_separada[1], nuevo_pc);
            log_info(logger, "## PID: %u - Ejecutando: JNZ - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            resultado = SEGUIR_EJECUTANDO;
            break;
        }

        /* ── SYSCALLS: la CPU las detecta y se las pasa al Kernel Scheduler ── */
        case MUTEX_CREATE:
        case MUTEX_LOCK:
        case MUTEX_UNLOCK:
        case MEM_ALLOC:
        case MEM_FREE:
        case SLEEP:
        case STDOUT:
        case STDIN:
        case INIT_PROC:
        case EXIT_PROC: {
            /* Guardamos contexto en KM y avisamos al KS el motivo de la syscall.
               El KS nos mandará un nuevo PID cuando corresponda.
               Por ahora enviamos el nombre de la syscall como string. */
            log_info(logger, "## PID: %u - Ejecutando: %s - %s %s",
                     pid_en_ejecucion,
                     instruccion_separada[0],
                     instruccion_separada[1] ? instruccion_separada[1] : "",
                     instruccion_separada[2] ? instruccion_separada[2] : "");
            resultado = SYSCALL;   /* señal para que cpu_ejecutar_ciclo devuelva el proceso al KS */
            break;
        }

        /* MOV_IN, MOV_OUT, COPY_MEM requieren memoria real → CP3 */
        case MOV_IN:
        case MOV_OUT:
        case COPY_MEM:
            log_warning(logger, "## PID: %u - Ejecutando: %s (mock - sin memoria aun)",
                        pid_en_ejecucion, instruccion_separada[0]);
            resultado = SEGUIR_EJECUTANDO;
            break;

        default:
            log_error(logger, "Execute: Comando no reconocido: %d", codigo_instruccion);
            resultado = -1;
            break;
    }

    liberar_string_array(instruccion_separada);
    return resultado;
}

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
        uint8_t* registro_destino2 = (uint8_t*)registro_destino;
        *registro_destino2 = (uint8_t)(*registro_destino2 + (uint8_t)origen);
        } else if (tamano_destino == 32) {
        uint32_t* registro_destino2 = (uint32_t*)registro_destino;
        *registro_destino2 += origen;
    }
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
        uint8_t* registro_destino2 = (uint8_t*)registro_destino;
        *registro_destino2 = (uint8_t)(*registro_destino2 - (uint8_t)origen);
    } else if (tamano_destino == 32) {
        uint32_t* registro_destino2 = (uint32_t*)registro_destino;
        *registro_destino2 -= origen;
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

int cpu_ejecutar_ciclo(void) {
    /* ── FETCH ── */
    fetch(los_registros_de_la_cpu->PC);
    atender_kernel_memory();   /* bloquea hasta recibir la instruccion de KM */

    /* ── DECODE ── */
    int codigo = decode();
    if (codigo < 0) {
        return -1;
    }

    /* ── EXECUTE ── */
    int resultado = ejecutar_instruccion(codigo);

    /* Si la instruccion NO modifico el PC, sumamos 1 */
    if (resultado == SEGUIR_EJECUTANDO) {
        los_registros_de_la_cpu->PC += 1;
    }

    /* ── CHECK INTERRUPT ── */
    /* Chequeamos si el KS nos mando una interrupcion (ej: fin de quantum).
       Como en CP2 no hay RR todavia, simplemente chequeamos sin bloquear. */
    if (check_interrupt()) {
        log_info(logger, "## Interrupcion recibida");
        /* Devolver proceso al KS con motivo INTERRUPCION */
        return INTERRUPCION;
    }

    return resultado;
}
