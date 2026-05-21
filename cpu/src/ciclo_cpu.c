#include <ciclo_cpu.h>
#include "main.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>


static t_registros_cpu registros_cpu = {0};
static t_registros_cpu* los_registros_de_la_cpu = &registros_cpu;
extern uint32_t pid_en_ejecucion;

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

static void devolver_proceso_al_ks(int motivo, const char* param1, const char* param2) {
    t_paquete* pkt = crear_paquete(DEVOLVER_PROCESO);
    agregar_int_a_paquete(pkt, (int)pid_en_ejecucion);
    agregar_int_a_paquete(pkt, motivo);
    if (param1 && param1[0] != '\0')
        agregar_a_paquete(pkt, (void*)param1, strlen(param1) + 1);
    if (param2 && param2[0] != '\0')
        agregar_a_paquete(pkt, (void*)param2, strlen(param2) + 1);
    enviar_paquete(pkt, cpu_cliente_kernel_scheduler);
    eliminar_paquete(pkt);
}

void fetch(int programCounter){
    t_paquete* paquete = crear_paquete(PEDIR_INSTRUCCION);
    agregar_int_a_paquete(paquete, (int)pid_en_ejecucion);   // cast explícito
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

    // Mapear string a código de instrucción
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

        case SUM: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) {
                log_error(logger, "SUM: parametros insuficientes");
                resultado = -1;
                break;
            }
            sum(instruccion_separada[1], instruccion_separada[2]);
            log_info(logger, "## PID: %u - Ejecutando: SUM - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            resultado = SEGUIR_EJECUTANDO;
            break;
        }

        case SUB: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) {
                log_error(logger, "SUB: parametros insuficientes");
                resultado = -1;
                break;
            }
            sub(instruccion_separada[1], instruccion_separada[2]);
            log_info(logger, "## PID: %u - Ejecutando: SUB - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            resultado = SEGUIR_EJECUTANDO;
            break;
        }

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
 
        // ── SYSCALLS ──
        // Estas instrucciones son detectadas por la CPU y devueltas al Kernel Scheduler
        
        case MUTEX_CREATE: {
            if (instruccion_separada[1] == NULL) {
                log_error(logger, "MUTEX_CREATE: nombre de mutex ausente");
                resultado = -1;
                break;
            }
            log_info(logger, "## PID: %u - Ejecutando: MUTEX_CREATE - %s", 
                     pid_en_ejecucion, instruccion_separada[1]);
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "MUTEX_CREATE", instruccion_separada[1]);
            resultado = RESULTADO_SYSCALL;
            break;
        }
        
        case MUTEX_LOCK: {
            if (instruccion_separada[1] == NULL) {
                log_error(logger, "MUTEX_LOCK: nombre de mutex ausente");
                resultado = -1;
                break;
            }
            log_info(logger, "## PID: %u - Ejecutando: MUTEX_LOCK - %s", 
                     pid_en_ejecucion, instruccion_separada[1]);
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "MUTEX_LOCK", instruccion_separada[1]);
            resultado = RESULTADO_SYSCALL;
            break;
        }
        
        case MUTEX_UNLOCK: {
            if (instruccion_separada[1] == NULL) {
                log_error(logger, "MUTEX_UNLOCK: nombre de mutex ausente");
                resultado = -1;
                break;
            }
            log_info(logger, "## PID: %u - Ejecutando: MUTEX_UNLOCK - %s", 
                     pid_en_ejecucion, instruccion_separada[1]);
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "MUTEX_UNLOCK", instruccion_separada[1]);
            resultado = RESULTADO_SYSCALL;
            break;
        }
        
        case MEM_ALLOC: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) {
                log_error(logger, "MEM_ALLOC: id segmento o tamaño ausentes");
                resultado = -1;
                break;
            }
            log_info(logger, "## PID: %u - Ejecutando: MEM_ALLOC - %s %s", 
                     pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "MEM_ALLOC", instruccion_separada[1]);
            resultado = RESULTADO_SYSCALL;
            break;
        }
        
        case MEM_FREE: {
            if (instruccion_separada[1] == NULL) {
                log_error(logger, "MEM_FREE: id segmento ausente");
                resultado = -1;
                break;
            }
            log_info(logger, "## PID: %u - Ejecutando: MEM_FREE - %s", 
                     pid_en_ejecucion, instruccion_separada[1]);
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "MEM_FREE", instruccion_separada[1]);
            resultado = RESULTADO_SYSCALL;
            break;
        }
        
        case SLEEP: {
            if (instruccion_separada[1] == NULL) {
                log_error(logger, "SLEEP: tiempo ausente");
                resultado = -1;
                break;
            }
            log_info(logger, "## PID: %u - Ejecutando: SLEEP - %s", 
                     pid_en_ejecucion, instruccion_separada[1]);
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "SLEEP", instruccion_separada[1]);
            resultado = RESULTADO_SYSCALL;
            break;
        }
        
        case STDOUT: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) {
                log_error(logger, "STDOUT: registro direccion o tamaño ausentes");
                resultado = -1;
                break;
            }
            log_info(logger, "## PID: %u - Ejecutando: STDOUT - %s %s", 
                     pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "STDOUT", instruccion_separada[1]);
            resultado = RESULTADO_SYSCALL;
            break;
        }
        
        case STDIN: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) {
                log_error(logger, "STDIN: registro direccion o tamaño ausentes");
                resultado = -1;
                break;
            }
            log_info(logger, "## PID: %u - Ejecutando: STDIN - %s %s", 
                     pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "STDIN", instruccion_separada[1]);
            resultado = RESULTADO_SYSCALL;
            break;
        }
        
        case INIT_PROC: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) {
                log_error(logger, "INIT_PROC: archivo o prioridad ausentes");
                resultado = -1;
                break;
            }
            log_info(logger, "## PID: %u - Ejecutando: INIT_PROC - %s %s", 
                     pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "INIT_PROC", instruccion_separada[1]);
            resultado = RESULTADO_SYSCALL;
            break;
        }
        
        case EXIT_PROC: {
            log_info(logger, "## PID: %u - Ejecutando: EXIT -", pid_en_ejecucion);
            devolver_proceso_al_ks((int)EXIT, "EXIT", "");
            resultado = RESULTADO_SYSCALL;
            break;
        }
 
        // ── INSTRUCCIONES CON MEMORIA (aún no implementadas - CP3) ──
        
        case MOV_IN: {
            log_info(logger, "## PID: %u - Ejecutando: MOV_IN - %s", pid_en_ejecucion, instruccion_separada[1]);
            
            t_paquete* pkt = crear_paquete(SYSCALL_REQUEST);
            agregar_a_paquete(pkt, "MOV_IN", 6);
            enviar_paquete(pkt, cpu_cliente_kernel_memory);
            eliminar_paquete(pkt);
        
            int cod_op = recibir_operacion(cpu_cliente_kernel_memory);
            if (cod_op == MENSAJE) {
                int tamanio = 0;
                void* buffer = recibir_buffer(&tamanio, cpu_cliente_kernel_memory);
                log_info(logger, "## PID: %u - MOV_IN OK", pid_en_ejecucion);
                free(buffer);
            }
            resultado = SEGUIR_EJECUTANDO;
            break;
        }
        
        case MOV_OUT: {
            log_info(logger, "## PID: %u - Ejecutando: MOV_OUT - %s", pid_en_ejecucion, instruccion_separada[1]);
            
            t_paquete* pkt = crear_paquete(SYSCALL_REQUEST);
            agregar_a_paquete(pkt, "MOV_OUT", 7);
            enviar_paquete(pkt, cpu_cliente_kernel_memory);
            eliminar_paquete(pkt);
        
            int cod_op = recibir_operacion(cpu_cliente_kernel_memory);
            if (cod_op == MENSAJE) {
                int tamanio = 0;
                void* buffer = recibir_buffer(&tamanio, cpu_cliente_kernel_memory);
                log_info(logger, "## PID: %u - MOV_OUT OK", pid_en_ejecucion);
                free(buffer);
            }
            resultado = SEGUIR_EJECUTANDO;
            break;
        }
        
        case COPY_MEM: {
            log_info(logger, "## PID: %u - Ejecutando: COPY_MEM - %s", pid_en_ejecucion, instruccion_separada[1]);
            
            t_paquete* pkt = crear_paquete(OPERACION_IO);
            enviar_paquete(pkt, cpu_cliente_kernel_memory);
            eliminar_paquete(pkt);
            
            int cod_op = recibir_operacion(cpu_cliente_kernel_memory);
            if (cod_op == MENSAJE) {
                int tamanio = 0;
                void* buffer = recibir_buffer(&tamanio, cpu_cliente_kernel_memory);
                
                // Buffer contiene: [int tamanio_campo][int valor]
                int desplazamiento = sizeof(int);  // Saltar tamaño del campo
                int espacio = 0;
                memcpy(&espacio, buffer + desplazamiento, sizeof(int));
                
                log_info(logger, "## PID: %u - Espacio libre: %d bytes", pid_en_ejecucion, espacio);
                free(buffer);
            }
            resultado = SEGUIR_EJECUTANDO;
            break;
        }
 
        default: {
            log_error(logger, "Execute: Comando no reconocido: %d", codigo_instruccion);
            resultado = -1;
            break;
        }
    }
 
    liberar_string_array(instruccion_separada);
    return resultado;
}
 
/**
 * SET: Asigna un valor a un registro
 * Caso especial: Si es PC, resta 1 para compensar el +1 al final del ciclo
 */
void set(char* nombre_registro, int num) {
    if (strcmp(nombre_registro, "PC") == 0) {
        // PC se resta 1 porque se sumará 1 al final del ciclo (excepto si fue modificado)
        los_registros_de_la_cpu->PC = num - 1;
        return;
    }
 
    escribir_registro_uint32(nombre_registro, (uint32_t)num);
}
 
/**
 * SUM: Suma el registro origen al registro destino
 * Resultado se almacena en destino
 * Maneja tanto registros de 8 como 32 bits
 */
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
        *reg = (uint8_t)(*reg + (uint8_t)origen);  // Overflow automático en 8 bits
    } else if (tamano_destino == 32) {
        uint32_t* reg = (uint32_t*)registro_destino;
        *reg += origen;
    }
    uint32_t resultado_final = 0;
    leer_registro_uint32(nombre_registro_destino, &resultado_final);
    log_debug(logger, "SUM %s + %s = %u", nombre_registro_destino, nombre_registro_origen, resultado_final);
}
 
/**
 * SUB: Resta el registro origen al registro destino
 * Resultado se almacena en destino
 */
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

/**
 * JNZ: Jump if Not Zero
 * Si el registro NO es cero, cambia el PC al valor especificado
 * Caso especial: PC se resta 1 para compensar el +1 al final del ciclo
 */
void jnz(char* nombre_registro, int nuevo_pc) {
    uint32_t contenido = 0;
    if (!leer_registro_uint32(nombre_registro, &contenido)) {
        log_error(logger, "JNZ: registro no valido [%s]", nombre_registro);
        return;
    }

    if (contenido != 0) {
        los_registros_de_la_cpu->PC = (uint32_t)(nuevo_pc - 1);  // Mismo caso especial que SET PC
    }
}
 
/**
 * CICLO DE INSTRUCCIÓN COMPLETO
 * Ejecuta: FETCH → DECODE → EXECUTE → CHECK_INTERRUPT
 * 
 * Si EXECUTE retorna:
 *   - SEGUIR_EJECUTANDO: incrementar PC y volver al FETCH
 *   - SYSCALL: devolver proceso al Kernel Scheduler
 *   - INTERRUPCION: detener ejecución
 *   - error (<0): parar la ejecución
 */
int cpu_ejecutar_ciclo(void) {
    // ── FETCH ──
    // Solicitar instrucción al Kernel Memory
    fetch(los_registros_de_la_cpu->PC);
    atender_kernel_memory();   // Bloquea hasta recibir la instrucción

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

        /* ── CHECK INTERRUPT ── */
        /* Chequeamos si el KS nos mando una interrupcion (ej: fin de quantum). */
        if (check_interrupt()) {
        return RESULTADO_INT;
        }
    }


    return resultado;
}
