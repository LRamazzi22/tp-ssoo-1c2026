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
static uint32_t pid_en_ejecucion = 0;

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
    uint32_t pid_en_ejecucion;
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

    if (!strcmp(instruccion_separada[0],"NOOP")) {
        return NOOP;
        
    } if (!strcmp(instruccion_separada[0],"SET")) {
        return SET;

    }else if (!strcmp(instruccion_separada[0],"MOV_IN")) {
        return MOV_IN;
        
    } else if (!strcmp(instruccion_separada[0], "MOV_OUT")) {
        return MOV_OUT;
        
    } else if (!strcmp(instruccion_separada[0], "SUM")) {
        return SUM;

    } else if (!strcmp(instruccion_separada[0], "SUB")) {
        return SUB;

    } else if (!strcmp(instruccion_separada[0], "JNZ")) {
        return JNZ;

    } 
     else {
        log_error(logger, "Decode: Comando no reconocido");
        return -1;
    }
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
            log_info(logger, "PID: %u - EJECUTANDO: NOOP", pid_en_ejecucion);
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
            log_info(logger, "PID: %u - EJECUTANDO: SET %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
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
            log_info(logger, "PID: %u - EJECUTANDO: SUM %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            resultado = SEGUIR_EJECUTANDO;
            break;

        case SUB:
            if (instruccion_separada[1] == NULL || instruccion_separada[2] == NULL) {
                log_error(logger, "SUB: parametros insuficientes");
                resultado = -1;
                break;
            }
            sub(instruccion_separada[1], instruccion_separada[2]);
            log_info(logger, "PID: %u - EJECUTANDO: SUB %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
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
            log_info(logger, "PID: %u - EJECUTANDO: JNZ %s %s", pid_en_ejecucion, instruccion_separada[1], instruccion_separada[2]);
            resultado = SEGUIR_EJECUTANDO;
            break;
        }

    default:
        printf("Execute: Comando no reconocido");
        return 1;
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
    fetch(los_registros_de_la_cpu->PC);
    atender_kernel_memory();

    int codigo = decode();
    if (codigo < 0) {
        return -1;
    }

    int resultado = execute(codigo);
    if (resultado == SEGUIR_EJECUTANDO) {
        los_registros_de_la_cpu->PC += 1;
    }
    return resultado;
}

    int tamano_datos = 0;
    void* registro_datos = apuntar_a_registro(reg_datos, &tamano_datos);

    tamano_datos = tamano_datos / 8;

    int tamano_direccion = 0;
    void* registro_direccion = apuntar_a_registro(reg_direccion, &tamano_direccion);

    direccion_fisica* dir_fisica;

    if (tamano_direccion == 8) {
        uint8_t* registro_direccion2 = (uint8_t*)registro_direccion;
        uint8_t contenido = *registro_direccion2;
        dir_fisica = traducir_dir_logica(pid_en_ejecucion,(int)contenido);

    } else if (tamano_direccion == 32) {
        uint32_t* registro_direccion2 = (uint32_t*)registro_direccion;
        uint32_t contenido = *registro_direccion2;
        dir_fisica = traducir_dir_logica(pid_en_ejecucion,(int)contenido);
    }

    if((tam_de_pags_memoria - dir_fisica ->desplazamiento) >= tamano_datos){
        t_paquete* paquete = crear_paquete(ESCRITURA_CODE);
        agregar_int_a_paquete(paquete, pid_en_ejecucion);
        agregar_int_a_paquete(paquete, dir_fisica ->dir_fisica_final);
        agregar_int_a_paquete(paquete, tamano_datos);
        agregar_a_paquete(paquete, registro_datos, tamano_datos);

        enviar_paquete(paquete,cpu_cliente_memoria);
        eliminar_paquete(paquete);

        bool confirm = confirmacion_escritura();

        if(!confirm){
            free(dir_fisica);
            return false;
        }

    }
    else{
        float tamano_datos_sobrantes = tamano_datos - (tam_de_pags_memoria - dir_fisica ->desplazamiento);

        int cant_nuevas_pags = ceil(tamano_datos_sobrantes / tam_de_pags_memoria);

        t_paquete* paquete2 = crear_paquete(ESCRITURA_CODE);
        agregar_int_a_paquete(paquete2, pid_en_ejecucion);
        agregar_int_a_paquete(paquete2, dir_fisica ->dir_fisica_final);
        agregar_int_a_paquete(paquete2, (tam_de_pags_memoria - dir_fisica ->desplazamiento));

        void* fraccion1_reg_datos = malloc(tam_de_pags_memoria - dir_fisica ->desplazamiento);

        memcpy(fraccion1_reg_datos,registro_datos, (tam_de_pags_memoria - dir_fisica ->desplazamiento));

        agregar_a_paquete(paquete2,fraccion1_reg_datos,(tam_de_pags_memoria - dir_fisica ->desplazamiento));


        enviar_paquete(paquete2,cpu_cliente_memoria);
        eliminar_paquete(paquete2);

        bool confirm = confirmacion_escritura();

        if(!confirm){
            free(dir_fisica);
            free(fraccion1_reg_datos);
            return false;
        }

        free(fraccion1_reg_datos);


        int nueva_pag = dir_fisica ->num_de_pag_base + 1;

        int bytes_restantes_a_copiar = tamano_datos_sobrantes;

        int desplazamiento_en_reg_datos = (tam_de_pags_memoria - dir_fisica ->desplazamiento);

        for (int i = 0; i < cant_nuevas_pags; i++){
            int nuevo_marco = solicitar_marco(pid_en_ejecucion, nueva_pag);
            nueva_pag++;

            //Como tenemos que continuar desde la anterior pagina, el desplazamiento en el nuevo marco es 0, por lo que la direccion fisica es

            int nueva_dir_fisica_final = nuevo_marco * tam_de_pags_memoria;

            if(bytes_restantes_a_copiar > tam_de_pags_memoria){
                t_paquete* paquete3 = crear_paquete(ESCRITURA_CODE);
                agregar_int_a_paquete(paquete3, pid_en_ejecucion);
                agregar_int_a_paquete(paquete3, nueva_dir_fisica_final);
                agregar_int_a_paquete(paquete3, tam_de_pags_memoria);

                void* fraccionx_reg_datos = malloc(tam_de_pags_memoria);

                memcpy(fraccionx_reg_datos,registro_datos + desplazamiento_en_reg_datos, tam_de_pags_memoria);

                agregar_a_paquete(paquete3,fraccionx_reg_datos,tam_de_pags_memoria);


                enviar_paquete(paquete3,cpu_cliente_memoria);
                eliminar_paquete(paquete3);

                bool confirm = confirmacion_escritura();

                if(!confirm){
                    free(dir_fisica);
                    free(fraccionx_reg_datos);
                    return false;
                }

                free(fraccionx_reg_datos);

                bytes_restantes_a_copiar = bytes_restantes_a_copiar - tam_de_pags_memoria;
                desplazamiento_en_reg_datos = desplazamiento_en_reg_datos + tam_de_pags_memoria;
            }
            else{
                t_paquete* paquete4 = crear_paquete(ESCRITURA_CODE);
                agregar_int_a_paquete(paquete4, pid_en_ejecucion);
                agregar_int_a_paquete(paquete4, nueva_dir_fisica_final);
                agregar_int_a_paquete(paquete4, bytes_restantes_a_copiar);

                void* fraccionX_reg_datos = malloc(bytes_restantes_a_copiar);

                memcpy(fraccionX_reg_datos,registro_datos + desplazamiento_en_reg_datos, bytes_restantes_a_copiar);

                agregar_a_paquete(paquete4,fraccionX_reg_datos, bytes_restantes_a_copiar);


                enviar_paquete(paquete4,cpu_cliente_memoria);
                eliminar_paquete(paquete4);


                bool confirm = confirmacion_escritura();

                if(!confirm){
                    free(dir_fisica);
                    free(fraccionX_reg_datos);
                    return false;
                }

                free(fraccionX_reg_datos);

                
            }
        }

    }

    
    if(tamano_datos == 1){
        uint8_t* registro_datos2 = (uint8_t*)registro_datos;
        log_info(logger_obligatorio, "PID: %d- Acción: ESCRIBIR - Dirección Fisica: %d - Valor: %d", pid_en_ejecucion, dir_fisica ->dir_fisica_final, *registro_datos2);
    }
    else if(tamano_datos == 4){
        uint32_t* registro_datos2 = (uint32_t*)registro_datos;
        log_info(logger_obligatorio, "PID: %d- Acción: ESCRIBIR - Dirección Fisica: %d - Valor: %d", pid_en_ejecucion, dir_fisica ->dir_fisica_final, *registro_datos2);
    }


    free(dir_fisica);    

   return true;
} */