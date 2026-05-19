#include "stdout.h"
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <commons/log.h>
#include <commons/collections/list.h>
#include <utils/utils.h> 


static void ejecutar_operacion_stdout(char* texto, uint32_t pid, t_log* logger) {
    // Log obligatorio de inicio
    log_info(logger, "## PID: <%u> Inicio de IO", pid); 
    
    // LOG OBLIGATORIO ESPECÍFICO DE STDOUT
    log_info(logger, "## PID: <%u> %s", pid, texto); 
    
    // Log obligatorio de fin
    log_info(logger, "## PID: <%u> Fin de IO", pid); 
}

void iniciar_interfaz_stdout(int fd_kernel, t_log* logger, t_config* config) {
    log_info(logger, "Interfaz STDOUT iniciada y esperando peticiones...");

    while (1) {
        
        int cod_op = recibir_operacion(fd_kernel);

        if (cod_op <= 0) {
            log_error(logger, "Se perdió la conexión con el Kernel Scheduler. Terminando interfaz.");
            break;
        }

        if (cod_op == OPERACION_IO) {
            t_list* paquete = recibir_paquete(fd_kernel);

            int* ptr_pid = list_get(paquete, 0);
            char* texto = (char*)list_get(paquete, 1);

            uint32_t pid = (uint32_t)(*ptr_pid);

            
            ejecutar_operacion_stdout(texto, pid, logger);

            t_paquete* paquete_fin = crear_paquete(IO_FINALIZADA);
            enviar_paquete(paquete_fin, fd_kernel);
            eliminar_paquete(paquete_fin);

            list_destroy_and_destroy_elements(paquete, free);
        } else {
            log_warning(logger, "Operacion desconocida recibida: %d", cod_op);
        }
    }
}