#include <ciclo_cpu.h>

char * instruccion_a_decodificar;

void fetch(int programCounter){
    uint32_t pid_en_ejecucion;
    t_paquete* paquete = crear_paquete(PEDIR_INSTRUCCION);
    agregar_int_a_paquete(paquete, pid_en_ejecucion);
    agregar_int_a_paquete(paquete, programCounter);
    enviar_paquete(paquete, cpu_cliente_kernel_memory);
    eliminar_paquete(paquete);
    log_info(logger, "## PID: %d - FETCH - Program Counter: %d", pid_en_ejecucion, programCounter);
}

int decode(){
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
    

    switch (codigo_instruccion)
    {
    case SET: // SET (Registro, Valor)
        int numero = atoi(instruccion_separada[2]);
        set(instruccion_separada[1], numero);
        log_info(logger, "PID: %d - EJECUTANDO: %s - %s %s",pid_en_ejecucion, instruccion_separada[0], instruccion_separada[1], 
        instruccion_separada[2]);
        return SEGUIR_EJECUTANDO;

    case SUM: // SUM (Registro Destino, Registro Origen)
        sum(instruccion_separada[1], instruccion_separada[2]);
        log_info(logger, "PID: %d - EJECUTANDO: %s - %s %s",pid_en_ejecucion, instruccion_separada[0], instruccion_separada[1], 
        instruccion_separada[2]);
        return SEGUIR_EJECUTANDO;

    case SUB: // SUB (Registro Destino, Registro Origen)
        sub(instruccion_separada[1], instruccion_separada[2]);
        log_info(logger, "PID: %d - EJECUTANDO: %s - %s %s",pid_en_ejecucion, instruccion_separada[0], instruccion_separada[1], 
        instruccion_separada[2]);
        return SEGUIR_EJECUTANDO;

    case JNZ: // JNZ (Registro, Instrucción)
        int nuevo_pc = atoi(instruccion_separada[2]);
        jnz(instruccion_separada[1], nuevo_pc);
        log_info(logger, "PID: %d - EJECUTANDO: %s - %s %s",pid_en_ejecucion, instruccion_separada[0], instruccion_separada[1], 
        instruccion_separada[2]);
        return SEGUIR_EJECUTANDO;

    case MOV_IN: //MOV IN (Registro Datos, Registro Dirección)
        mov_in(instruccion_separada[1],instruccion_separada[2]);
        log_info(logger, "PID: %d - EJECUTANDO: %s - %s %s",pid_en_ejecucion, instruccion_separada[0], instruccion_separada[1], instruccion_separada[2]);
        return SEGUIR_EJECUTANDO;

    case MOV_OUT: //MOV OUT (Registro Dirección, Registro Datos)
        bool ok2 = mov_out(instruccion_separada[1],instruccion_separada[2]);
        log_info(logger, "PID: %d - EJECUTANDO: %s - %s %s",pid_en_ejecucion, instruccion_separada[0], instruccion_separada[1], instruccion_separada[2]);

        if(ok2){
            return SEGUIR_EJECUTANDO;
        }
        else{
            return SIN_MEMORIA;
        }
    

    default:
        printf("Execute: Comando no reconocido");
        return 1;
    }

    return -1;
}

void set(char* nombre_registro, int num){
    if(strcmp(nombre_registro, "PC")==0){
        *los_registros_de_la_cpu ->PC = num - 1; //Asi, si seteas el PC; queda el numero que querias y no uno mas
    }
    else{
        int tamano = 0;
        void* registro = apuntar_a_registro(nombre_registro, &tamano);
        if (registro == NULL) {
            printf("Es NULL\n");
        }
        if (tamano == 8) {
            uint8_t* registro2 = (uint8_t*)registro;
            *registro2 = num;
        } else if (tamano == 32) {
            uint32_t* registro2 = (uint32_t*)registro;
            *registro2 = num;
        }
    }
    
}

void sum(char* nombre_registro_destino, char* nombre_registro_origen){
    int tamano_origen = 0;
    void* registro_origen = apuntar_a_registro(nombre_registro_origen, &tamano_origen);
    int contenido_origen = 0;

    if (tamano_origen == 8) {
        uint8_t* registro_origen2 = (uint8_t*)registro_origen;
        contenido_origen = *registro_origen2;
        
    } else if (tamano_origen == 32) {
        uint32_t* registro_origen2 = (uint32_t*)registro_origen;
        contenido_origen = *registro_origen2;
    }

    int tamano_destino = 0;
    void* registro_destino = apuntar_a_registro(nombre_registro_destino, &tamano_destino);

    if (tamano_destino == 8) {
        uint8_t* registro_destino2 = (uint8_t*)registro_destino;
        *registro_destino2 += contenido_origen;
        printf("%u\n", *registro_destino2);
    } else if (tamano_destino == 32) {
        uint32_t* registro_destino2 = (uint32_t*)registro_destino;
        *registro_destino2 += contenido_origen;
        printf("%u\n", *registro_destino2);
    }
}

void sub(char* nombre_registro_destino, char* nombre_registro_origen){
    int tamano_origen = 0;
    void* registro_origen = apuntar_a_registro(nombre_registro_origen, &tamano_origen);
    int contenido_origen = 0;

    if (tamano_origen == 8) {
        uint8_t* registro_origen2 = (uint8_t*)registro_origen;
        contenido_origen = *registro_origen2;
        
    } else if (tamano_origen == 32) {
        uint32_t* registro_origen2 = (uint32_t*)registro_origen;
        contenido_origen = *registro_origen2;
    }

    int tamano_destino = 0;
    void* registro_destino = apuntar_a_registro(nombre_registro_destino, &tamano_destino);

    if (tamano_destino == 8) {
        uint8_t* registro_destino2 = (uint8_t*)registro_destino;
        *registro_destino2 -= contenido_origen;
        printf("%u\n", *registro_destino2);
    } else if (tamano_destino == 32) {
        uint32_t* registro_destino2 = (uint32_t*)registro_destino;
        *registro_destino2 -= contenido_origen;
        printf("%u\n", *registro_destino2);
    }
}

void jnz(char* nombre_registro, int nuevo_pc){
    int tamano = 0;
    void* registro = apuntar_a_registro(nombre_registro, &tamano);
    int contenido = -1;
    
    if (tamano == 8) {
        uint8_t* registro2 = (uint8_t*)registro;
        contenido = *registro2;
        
    } else if (tamano == 32) {
        uint32_t* registro2 = (uint32_t*)registro;
        contenido = *registro2;
    }
    
    if(contenido){
        *los_registros_de_la_cpu -> PC = nuevo_pc -1;
    }
}

/* void mov_in(char* reg_datos, char* reg_direccion){ //GRAN PARTE DE LO QUE ESTA ACA DEBERIA PODER MODULARIZARCE EN FUNCIONES DENTRO DE LA MMU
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
        t_paquete* paquete = crear_paquete(LECTURA_CODE);
        agregar_int_a_paquete(paquete, pid_en_ejecucion);
        agregar_int_a_paquete(paquete, dir_fisica ->dir_fisica_final);
        agregar_int_a_paquete(paquete, tamano_datos);

        enviar_paquete(paquete,cpu_cliente_memoria);
        eliminar_paquete(paquete);

        void* leido = recibir_lectura();

        memcpy(registro_datos,leido,tamano_datos);

        free(leido);
    }
    else{
        float tamano_datos_sobrantes = tamano_datos - (tam_de_pags_memoria - dir_fisica ->desplazamiento);

        int cant_nuevas_pags = ceil(tamano_datos_sobrantes / tam_de_pags_memoria);

        t_paquete* paquete2 = crear_paquete(LECTURA_CODE);
        agregar_int_a_paquete(paquete2, pid_en_ejecucion);
        agregar_int_a_paquete(paquete2, dir_fisica ->dir_fisica_final);
        agregar_int_a_paquete(paquete2, (tam_de_pags_memoria - dir_fisica ->desplazamiento));

        enviar_paquete(paquete2,cpu_cliente_memoria);
        eliminar_paquete(paquete2);

        void* leido1 = recibir_lectura();

        memcpy(registro_datos,leido1,(tam_de_pags_memoria - dir_fisica ->desplazamiento));

        free(leido1);

        int nueva_pag = dir_fisica ->num_de_pag_base + 1;

        int bytes_restantes_a_copiar = tamano_datos_sobrantes;

        int desplazamiento_en_reg_datos = (tam_de_pags_memoria - dir_fisica ->desplazamiento);

        for (int i = 0; i < cant_nuevas_pags; i++){
            int nuevo_marco = solicitar_marco(pid_en_ejecucion, nueva_pag);
            nueva_pag++;

            //Como tenemos que continuar desde la anterior pagina, el desplazamiento en el nuevo marco es 0, por lo que la direccion fisica es

            int nueva_dir_fisica_final = nuevo_marco * tam_de_pags_memoria;

            if(bytes_restantes_a_copiar > tam_de_pags_memoria){
                t_paquete* paquete3 = crear_paquete(LECTURA_CODE);
                agregar_int_a_paquete(paquete3, pid_en_ejecucion);
                agregar_int_a_paquete(paquete3, nueva_dir_fisica_final);
                agregar_int_a_paquete(paquete3, tam_de_pags_memoria);

                enviar_paquete(paquete3,cpu_cliente_memoria);
                eliminar_paquete(paquete3);

                void* leido2 = recibir_lectura();

                memcpy(registro_datos + desplazamiento_en_reg_datos, leido2, tam_de_pags_memoria);

                bytes_restantes_a_copiar = bytes_restantes_a_copiar - tam_de_pags_memoria;
                desplazamiento_en_reg_datos = desplazamiento_en_reg_datos + tam_de_pags_memoria;

                free(leido2);
            }
            else{
                t_paquete* paquete4 = crear_paquete(LECTURA_CODE);
                agregar_int_a_paquete(paquete4, pid_en_ejecucion);
                agregar_int_a_paquete(paquete4, nueva_dir_fisica_final);
                agregar_int_a_paquete(paquete4, bytes_restantes_a_copiar);

                enviar_paquete(paquete4,cpu_cliente_memoria);
                eliminar_paquete(paquete4);

                void* leido3 = recibir_lectura();

                memcpy(registro_datos + desplazamiento_en_reg_datos, leido3, bytes_restantes_a_copiar);

                free(leido3);
            }
        }

    }
    
    
    if(tamano_datos == 1){
        uint8_t* registro_datos2 = (uint8_t*)registro_datos;
        log_info(logger_obligatorio, "PID: %d- Acción: LEER - Dirección Fisica: %d - Valor: %d", pid_en_ejecucion, dir_fisica ->dir_fisica_final, *registro_datos2);
    }
    else if(tamano_datos == 4){
        uint32_t* registro_datos2 = (uint32_t*)registro_datos;
        log_info(logger_obligatorio, "PID: %d- Acción: LEER - Dirección Fisica: %d - Valor: %d", pid_en_ejecucion, dir_fisica ->dir_fisica_final, *registro_datos2);
    }
    

    free(dir_fisica);
    
} */

/* bool mov_out(char* reg_direccion, char* reg_datos){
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