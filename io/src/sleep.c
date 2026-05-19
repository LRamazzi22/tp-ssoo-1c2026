#include <sleep.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/collections/list.h>
#include <utils/utils.h>

void ejecutar_operacion_sleep(int tiempo_ms, int pid, t_log* logger) {
    
    log_info(logger, "## PID: <%d> Inicio de IO", pid);
    
    log_info(logger, "## PID: <%d> Haciendo sleep por <%d> milisegundos.", pid, tiempo_ms);
    
    usleep(tiempo_ms * 1000);
    
    log_info(logger, "## PID: <%d> Fin de IO", pid);
}

void iniciar_interfaz_sleep(int fd_kernel, t_log* logger, t_config* config) {
    log_info(logger, "Interfaz SLEEP iniciada y esperando peticiones...");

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
        int* ptr_tiempo = list_get(paquete, 1);

        uint32_t pid = (uint32_t)(*ptr_pid);
        int tiempo_ms = *ptr_tiempo;

        // Ejecutamos el sleep real con sus logs
        ejecutar_operacion_sleep(tiempo_ms, pid, logger);

        // Le avisamos al Kernel Scheduler que liberamos al Proceso
        t_paquete* paquete_fin = crear_paquete(IO_FINALIZADA);
        enviar_paquete(paquete_fin, fd_kernel);
        eliminar_paquete(paquete_fin);

        list_destroy_and_destroy_elements(paquete, free);
        }
        else{
            log_warning(logger, "Operacion desconocida recibida: %d", cod_op);
        }
    }
}