#include <readline/readline.h>
#include <commons/log.h>
#include <stdin.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <commons/config.h>
#include <commons/collections/list.h>
#include <utils/utils.h>



char* ejecutar_operacion_stdin(int tamaño_pedido, uint32_t pid, t_log* logger) {
    log_info(logger, "## PID: %u - Inicio de IO", pid);

    char mensaje_ingreso[80];
    snprintf(mensaje_ingreso, sizeof(mensaje_ingreso), "## PID: %u - Ingrese %d caracteres: ", pid, tamaño_pedido);
    log_info(logger, "%s", mensaje_ingreso);

    // readline() aloja memoria dinámicamente, así que hay que liberarla después.
    // Devuelve NULL si el usuario cierra la entrada (Ctrl+D): lo tratamos como
    // una cadena vacía para no romper la IO.
    char* input_leido = readline(mensaje_ingreso);
    if (input_leido == NULL) {
        log_warning(logger, "## PID: %u - Entrada cerrada, se completa con '\\0'", pid);
        input_leido = strdup("");
    }

    // Preparamos el buffer final (+1 para asegurar siempre el \0 al final)
    char* texto_final = malloc(tamaño_pedido + 1);
    memset(texto_final,0,tamaño_pedido);

    // strncpy corta si sobra, y rellena con \0 si falta
    strncpy(texto_final, input_leido, tamaño_pedido);
    texto_final[tamaño_pedido] = '\0';

    log_info(logger, "## PID: %u - Fin de IO", pid);

    free(input_leido);

    return texto_final;
}

void iniciar_interfaz_stdin(int fd_kernel, t_log* logger, t_config* config) {
    log_info(logger, "Interfaz STDIN iniciada y esperando peticiones...");

    while (1) {
        int cod_op = recibir_operacion(fd_kernel);

        if(cod_op <=0){
            log_error(logger, "Se perdió la conexión con el Kernel Scheduler. Terminando interfaz.");
            break;
        }
        if(cod_op== OPERACION_IO){
        t_list* paquete = recibir_paquete(fd_kernel);
        if (paquete == NULL) {
            log_error(logger, "Se perdió la conexión con el Kernel Scheduler. Terminando interfaz.");
            break;
        }

        // Deserializamos los datos esenciales que mandó el Scheduler
        int* ptr_pid = list_get(paquete, 0);
        int* ptr_tamanio = list_get(paquete, 1);
        int tamanio_pedido= *ptr_tamanio;

        uint32_t pid = (uint32_t)(*ptr_pid);


        char* texto_a_enviar = ejecutar_operacion_stdin(tamanio_pedido, pid, logger);

        // Armo el paquete y lo mando
        t_paquete* paquete_fin = crear_paquete(IO_FINALIZADA);
        agregar_int_a_paquete(paquete_fin, tamanio_pedido);
        agregar_a_paquete(paquete_fin, texto_a_enviar, tamanio_pedido);
        enviar_paquete(paquete_fin, fd_kernel);
        eliminar_paquete(paquete_fin);

        // Libero la memoria pedida
        free(texto_a_enviar);
        list_destroy_and_destroy_elements(paquete, free);
        }
        else{
            log_warning(logger, "Operacion desconocida recibida: %d", cod_op);
        }
    }
}
