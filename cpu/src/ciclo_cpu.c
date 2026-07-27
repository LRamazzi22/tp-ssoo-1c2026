#include "ciclo_cpu.h"
#include "conexiones.h"
#include "registros.h"
#include "instrucciones.h"
#include "syscalls.h"
#include "mmu.h"
#include "main.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static void liberar_string_array(char** array) {
    if (!array) return;
    for (int i = 0; array[i] != NULL; i++) free(array[i]);
    free(array);
}

void fetch(int programCounter) {
    t_paquete* paquete = crear_paquete(PEDIR_INSTRUCCION);
    agregar_int_a_paquete(paquete, (int)pid_en_ejecucion);
    agregar_int_a_paquete(paquete, programCounter);
    if (cpu_cliente_kernel_memory >= 0) {
        enviar_paquete(paquete, cpu_cliente_kernel_memory);
    } else {
        log_warning(logger, "FETCH: no hay conexion a Kernel Memory");
    }
    eliminar_paquete(paquete);
    log_info(logger, "## PID: %u - FETCH - Program Counter: %d", pid_en_ejecucion, programCounter);
}

int decode(void) {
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
    else log_error(logger, "Decode: Comando no reconocido: %s", instruccion_separada[0]);

    liberar_string_array(instruccion_separada);
    return codigo;
}

int ejecutar_instruccion(int codigo_instruccion) {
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
            break;

        case SET: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) { resultado = -1; break; }
            set(instruccion_separada[1], atoi(instruccion_separada[2]));
            log_info(logger, "## PID: %u - Ejecutando: SET - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            break;
        }

        case SUM: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) { resultado = -1; break; }
            sum(instruccion_separada[1], instruccion_separada[2]);
            log_info(logger, "## PID: %u - Ejecutando: SUM - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            break;
        }

        case SUB: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) { resultado = -1; break; }
            sub(instruccion_separada[1], instruccion_separada[2]);
            log_info(logger, "## PID: %u - Ejecutando: SUB - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            break;
        }

        case JNZ: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) { resultado = -1; break; }
            jnz(instruccion_separada[1], atoi(instruccion_separada[2]));
            log_info(logger, "## PID: %u - Ejecutando: JNZ - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            break;
        }

        case MUTEX_CREATE: {
            if (instruccion_separada[1] == NULL) { resultado = -1; break; }
            log_info(logger, "## PID: %u - Ejecutando: MUTEX_CREATE - %s", pid_en_ejecucion, instruccion_separada[1]);
            los_registros_de_la_cpu->PC += 1;
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "MUTEX_CREATE", instruccion_separada[1], NULL);
            resultado = RESULTADO_SYSCALL;
            break;
        }

        case MUTEX_LOCK: {
            if (instruccion_separada[1] == NULL) { resultado = -1; break; }
            log_info(logger, "## PID: %u - Ejecutando: MUTEX_LOCK - %s", pid_en_ejecucion, instruccion_separada[1]);
            los_registros_de_la_cpu->PC += 1;
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "MUTEX_LOCK", instruccion_separada[1], NULL);
            resultado = RESULTADO_SYSCALL;
            break;
        }

        case MUTEX_UNLOCK: {
            if (instruccion_separada[1] == NULL) { resultado = -1; break; }
            log_info(logger, "## PID: %u - Ejecutando: MUTEX_UNLOCK - %s", pid_en_ejecucion, instruccion_separada[1]);
            los_registros_de_la_cpu->PC += 1;
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "MUTEX_UNLOCK", instruccion_separada[1], NULL);
            resultado = RESULTADO_SYSCALL;
            break;
        }

        case MEM_ALLOC: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) { resultado = -1; break; }
            log_info(logger, "## PID: %u - Ejecutando: MEM_ALLOC - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            los_registros_de_la_cpu->PC += 1;
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "MEM_ALLOC", instruccion_separada[1], instruccion_separada[2]);
            resultado = RESULTADO_SYSCALL;
            break;
        }

        case MEM_FREE: {
            if (instruccion_separada[1] == NULL) { resultado = -1; break; }
            log_info(logger, "## PID: %u - Ejecutando: MEM_FREE - %s", pid_en_ejecucion, instruccion_separada[1]);
            los_registros_de_la_cpu->PC += 1;
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "MEM_FREE", instruccion_separada[1], NULL);
            resultado = RESULTADO_SYSCALL;
            break;
        }

        case SLEEP: {
            if (instruccion_separada[1] == NULL) { resultado = -1; break; }
            log_info(logger, "## PID: %u - Ejecutando: SLEEP - %s", pid_en_ejecucion, instruccion_separada[1]);
            los_registros_de_la_cpu->PC += 1;
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "SLEEP", instruccion_separada[1], NULL);
            resultado = RESULTADO_SYSCALL;
            break;
        }

       case STDOUT: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) { 
                resultado = -1; 
                break; 
            }
            
            const char* reg_dir = instruccion_separada[1];
            const char* reg_tam = instruccion_separada[2];

            uint32_t dir_logica = 0;
            uint32_t tamanio = 0;

            // 1. Extraemos los números reales de los registros
            if (!leer_registro_uint32(reg_dir, &dir_logica) || !leer_registro_uint32(reg_tam, &tamanio)) {
                log_error(logger, "STDOUT: Registros inválidos [%s] o [%s]", reg_dir, reg_tam);
                resultado = -1; 
                break;
            }

            // 2. Traducimos con la MMU (¡Atajamos el Segmentation Fault!)
            uint32_t dir_fisica = 0;
            if (mmu_traducir(dir_logica, tamanio, &dir_fisica) != 0) {
                devolver_proceso_al_ks((int)SEG_FAULT, NULL, NULL, NULL);
                resultado = RESULTADO_SYSCALL; 
                break;
            }

            // 3. Enviamos la dirección LÓGICA (no la física): KM la traduce recién
            //    al momento de leer/escribir, con la tabla de segmentos vigente.
            //    Si tradujéramos acá, la física quedaría obsoleta si el segmento se
            //    mueve (compactación/suspensión) mientras la IO está pendiente.
            char arg1_logica[32];
            char arg2_tamanio[32];
            snprintf(arg1_logica, sizeof(arg1_logica), "%u", dir_logica);
            snprintf(arg2_tamanio, sizeof(arg2_tamanio), "%u", tamanio);

            log_info(logger, "## PID: %u - Ejecutando: STDOUT - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);

            los_registros_de_la_cpu->PC += 1;

            // 4. Mandamos los strings de los números al Kernel Scheduler
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "STDOUT", arg1_logica, arg2_tamanio);
            resultado = RESULTADO_SYSCALL;
            break;
        }

        case STDIN: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) { 
                resultado = -1; 
                break; 
            }
            
            const char* reg_dir = instruccion_separada[1];
            const char* reg_tam = instruccion_separada[2];

            uint32_t dir_logica = 0;
            uint32_t tamanio = 0;

            if (!leer_registro_uint32(reg_dir, &dir_logica) || !leer_registro_uint32(reg_tam, &tamanio)) {
                log_error(logger, "STDIN: Registros inválidos [%s] o [%s]", reg_dir, reg_tam);
                resultado = -1; 
                break;
            }

            uint32_t dir_fisica = 0;
            if (mmu_traducir(dir_logica, tamanio, &dir_fisica) != 0) {
                devolver_proceso_al_ks((int)SEG_FAULT, NULL, NULL, NULL);
                resultado = RESULTADO_SYSCALL; 
                break;
            }

            // Enviamos la dirección LÓGICA: KM traduce al momento de escribir
            // (evita usar una física obsoleta si el segmento se movió mientras
            //  el proceso estuvo bloqueado/suspendido esperando el input).
            char arg1_logica[32];
            char arg2_tamanio[32];
            snprintf(arg1_logica, sizeof(arg1_logica), "%u", dir_logica);
            snprintf(arg2_tamanio, sizeof(arg2_tamanio), "%u", tamanio);

            log_info(logger, "## PID: %u - Ejecutando: STDIN - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);

            los_registros_de_la_cpu->PC += 1;
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "STDIN", arg1_logica, arg2_tamanio);
            resultado = RESULTADO_SYSCALL;
            break;
        }

        case INIT_PROC: {
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) { resultado = -1; break; }
            log_info(logger, "## PID: %u - Ejecutando: INIT_PROC - %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            los_registros_de_la_cpu->PC += 1;
            devolver_proceso_al_ks(SYSCALL_REQUEST_CODE, "INIT_PROC", instruccion_separada[1], instruccion_separada[2]);
            resultado = RESULTADO_SYSCALL;
            break;
        }

        case EXIT_PROC: {
            log_info(logger, "## PID: %u - Ejecutando: EXIT -", pid_en_ejecucion);
            los_registros_de_la_cpu->PC += 1;
            devolver_proceso_al_ks((int)EXIT, "EXIT", NULL, NULL);
            resultado = RESULTADO_SYSCALL;
            break;
        }

        case MOV_IN: {
            // MOV_IN REG  =>  REG = Memoria[SI]
            if (instruccion_separada[1] == NULL) { resultado = -1; break; }
            const char* reg_dest = instruccion_separada[1];

            int tam_reg = 0;
            void* ptr_reg = apuntar_a_registro(reg_dest, &tam_reg);
            if (ptr_reg == NULL) {
                log_error(logger, "MOV_IN: registro invalido [%s]", reg_dest);
                resultado = -1; break;
            }
            uint32_t tam_bytes = (tam_reg == 8) ? 1 : 4;

            uint32_t dir_logica = los_registros_de_la_cpu->SI;
            uint32_t dir_fisica = 0;
            if (mmu_traducir(dir_logica, tam_bytes, &dir_fisica) != 0) {
                devolver_proceso_al_ks((int)SEG_FAULT, NULL, NULL, NULL);
                resultado = RESULTADO_SYSCALL; break;
            }

            uint32_t valor = 0;
            if (leer_memoria_fisica(dir_fisica, tam_bytes, &valor) != 0) {
                resultado = -1; break;
            }

            if (tam_reg == 8)
                *((uint8_t*)ptr_reg)  = (uint8_t)valor;
            else
                *((uint32_t*)ptr_reg) = valor;

            log_info(logger, "## PID: %u - Ejecutando: MOV_IN - %s (SI:%u → fis:%u = %u)",
                     pid_en_ejecucion, reg_dest, dir_logica, dir_fisica, valor);
            break;
        }

        case MOV_OUT: {
            // MOV_OUT REG  =>  Memoria[DI] = REG
            if (instruccion_separada[1] == NULL) { resultado = -1; break; }
            const char* reg_src = instruccion_separada[1];

            uint32_t valor = 0;
            if (!leer_registro_uint32(reg_src, &valor)) {
                log_error(logger, "MOV_OUT: registro invalido [%s]", reg_src);
                resultado = -1; break;
            }

            int tam_reg = 0;
            apuntar_a_registro(reg_src, &tam_reg);
            uint32_t tam_bytes = (tam_reg == 8) ? 1 : 4;

            uint32_t dir_logica = los_registros_de_la_cpu->DI;
            uint32_t dir_fisica = 0;
            if (mmu_traducir(dir_logica, tam_bytes, &dir_fisica) != 0) {
                devolver_proceso_al_ks((int)SEG_FAULT, NULL, NULL, NULL);
                resultado = RESULTADO_SYSCALL; break;
            }

            if (escribir_memoria_fisica(dir_fisica, tam_bytes, &valor) != 0) {
                resultado = -1; break;
            }

            log_info(logger, "## PID: %u - Ejecutando: MOV_OUT - %s (val:%u → DI:%u fis:%u)",
                     pid_en_ejecucion, reg_src, valor, dir_logica, dir_fisica);
            break;
        }
        
        case COPY_MEM: {
            // COPY_MEM Registro  =>  Memoria[DI] = Memoria[SI] (Registro bytes)
            if (instruccion_separada[1] == NULL) { resultado = -1; break; }
            uint32_t tamanio = 0;
            if (!leer_registro_uint32(instruccion_separada[1], &tamanio)) {
                log_error(logger, "COPY_MEM: registro invalido [%s]", instruccion_separada[1]);
                resultado = -1; break;
            }
            if (tamanio == 0) { resultado = -1; break; }

            uint32_t dir_fisica_src = 0;
            if (mmu_traducir(los_registros_de_la_cpu->SI, tamanio, &dir_fisica_src) != 0) {
                devolver_proceso_al_ks((int)SEG_FAULT, NULL, NULL, NULL);
                resultado = RESULTADO_SYSCALL; break;
            }

            uint32_t dir_fisica_dst = 0;
            if (mmu_traducir(los_registros_de_la_cpu->DI, tamanio, &dir_fisica_dst) != 0) {
                devolver_proceso_al_ks((int)SEG_FAULT, NULL, NULL, NULL);
                resultado = RESULTADO_SYSCALL; break;
            }

            void* buffer_copia = malloc(tamanio);
            if (buffer_copia == NULL) { resultado = -1; break; }

            if (leer_memoria_fisica(dir_fisica_src, tamanio, buffer_copia) != 0) {
                free(buffer_copia); resultado = -1; break;
            }

            if (escribir_memoria_fisica(dir_fisica_dst, tamanio, buffer_copia) != 0) {
                free(buffer_copia); resultado = -1; break;
            }

            free(buffer_copia);
            log_info(logger, "## PID: %u - Ejecutando: COPY_MEM - %u bytes (SI:%u fis:%u → DI:%u fis:%u)",
                     pid_en_ejecucion, tamanio,
                     los_registros_de_la_cpu->SI, dir_fisica_src,
                     los_registros_de_la_cpu->DI, dir_fisica_dst);
            break;
        }

        default:
            log_error(logger, "Execute: Comando no reconocido: %d", codigo_instruccion);
            resultado = -1;
            break;
    }

    liberar_string_array(instruccion_separada);
    return resultado;
}

int cpu_ejecutar_ciclo(void) {
    fetch(los_registros_de_la_cpu->PC);
    if (atender_kernel_memory() < 0) return -1;

    int codigo = decode();
    if (codigo < 0) return -1;

    int resultado = ejecutar_instruccion(codigo);

    if (resultado == SEGUIR_EJECUTANDO) {
        los_registros_de_la_cpu->PC += 1;
        int int_tipo = check_interrupt();
        if (int_tipo == 2) return RESULTADO_INT_QUANTUM;
        if (int_tipo == 1) return RESULTADO_INT;
        if (int_tipo < 0) return RESULTADO_KS_CAIDO;   // el KS cerró: cortar el ciclo aunque el proceso no haga syscalls
    }

    return resultado;
}
