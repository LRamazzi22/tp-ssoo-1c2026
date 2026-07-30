#include <syscall_handler.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <pthread.h>
#include <commons/log.h>
#include <utils/utils.h>

#include <gestor_procesos.h>
#include <gestor_cpus.h>
#include <mutex_manager.h>
#include <IoManager.h>
#include <planificador_largo_plazo.h>
#include <planificador_mediano_plazo.h>

extern t_log* logger;
extern int fd_kernel_memory;
extern pthread_mutex_t mutex_km_write;
extern pthread_mutex_t mutex_planificacion;
extern volatile bool compactando;

/* Helper: consume un mensaje async inesperado de KM durante una lectura sincrónica.
   Retorna el próximo cod_op que no sea async. */
int leer_operacion_km_skip_async(void) {
    while (1) {
        int cod = recibir_operacion(fd_kernel_memory);
        if (cod == NUEVA_MEMORIA_DISPONIBLE) {
            int tam = 0;
            void* buf = recibir_buffer(&tam, fd_kernel_memory);
            log_info(logger, "## Kernel Memory notificó nueva memoria disponible");
            free(buf);
            /* Disparar intento de des-suspensión de Procesos en SUSP.READY. */
            mediano_plazo_notificar_memoria_disponible();
            continue;
        }
        if (cod == MEMORIA_CORRUPTA) {
            int tam = 0;
            void* buf = recibir_buffer(&tam, fd_kernel_memory);
            free(buf);
            log_error(logger, "BSOD: Kernel Memory reportó corrupción de memoria");
            finalizar_todos_los_procesos();
            _exit(EXIT_FAILURE);
        }
        return cod;
    }
}

t_resultado_syscall syscall_handler_procesar(uint32_t pid,
                                             const char* nombre,
                                             const char* parametro1,
                                             const char* parametro2) {
    if (!nombre) {
        log_error(logger, "Syscall sin nombre del PID %u", pid);
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    log_info(logger, "## (%u) - Solicitó syscall: %s", pid, nombre);

    t_pcb* pcb = buscar_pcb_por_pid(pid);
    if (!pcb) {
        log_error(logger, "PID %u no encontrado para syscall %s", pid, nombre);
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    if (strcmp(nombre, "STDOUT") == 0) {
        uint32_t dir_logica = parametro1 ? (uint32_t)atoi(parametro1) : 0;
        uint32_t tamanio = parametro2 ? (uint32_t)atoi(parametro2) : 0;

        pthread_mutex_lock(&mutex_km_write);
        t_paquete* pkt = crear_paquete(LEER_MEMORIA);
        agregar_a_paquete(pkt, &pid, sizeof(uint32_t));
        agregar_a_paquete(pkt, &dir_logica, sizeof(uint32_t));
        agregar_a_paquete(pkt, &tamanio, sizeof(uint32_t));
        enviar_paquete(pkt, fd_kernel_memory);
        eliminar_paquete(pkt);

        int cod_op = leer_operacion_km_skip_async();
        char* texto_leido = NULL;
        if (cod_op == IO_FINALIZADA) {
            t_list* paquete_km = recibir_paquete(fd_kernel_memory);
            if (paquete_km && list_size(paquete_km) > 0) {
                void* datos = list_get(paquete_km, 0);
                texto_leido = malloc(tamanio + 1);
                memcpy(texto_leido, datos, tamanio);
                texto_leido[tamanio] = '\0';
            }
            if (paquete_km) list_destroy_and_destroy_elements(paquete_km, free);
        } else {
            log_error(logger, "STDOUT: respuesta inesperada de KM: %d", cod_op);
            int tam = 0; void* buf = recibir_buffer(&tam, fd_kernel_memory); free(buf);
        }
        pthread_mutex_unlock(&mutex_km_write);

        pcb_cambiar_estado(pcb, BLOCK);
        io_manager_encolar_bloqueado("STDOUT", pcb, 0, 0, texto_leido);
        mediano_plazo_al_bloquear(pcb);
        free(texto_leido);
        return SYSCALL_RESULTADO_BLOQUEAR;
    }

    if (strcmp(nombre, "STDIN") == 0) {
        uint32_t dir_logica = parametro1 ? (uint32_t)atoi(parametro1) : 0;
        uint32_t tamanio = parametro2 ? (uint32_t)atoi(parametro2) : 0;

        pcb_cambiar_estado(pcb, BLOCK);
        io_manager_encolar_bloqueado("STDIN", pcb, tamanio, dir_logica, NULL);
        mediano_plazo_al_bloquear(pcb);
        return SYSCALL_RESULTADO_BLOQUEAR;
    }

    if (strcmp(nombre, "SLEEP") == 0) {
        int tiempo_ms = parametro1 ? atoi(parametro1) : 0;
        pcb_cambiar_estado(pcb, BLOCK);
        io_manager_encolar_bloqueado("SLEEP", pcb, tiempo_ms, 0, NULL);
        mediano_plazo_al_bloquear(pcb);
        return SYSCALL_RESULTADO_BLOQUEAR;
    }

    if (strcmp(nombre, "MUTEX_CREATE") == 0) {
        mutex_create(parametro1 ? parametro1 : "MUTEX_SIN_NOMBRE");
        return SYSCALL_RESULTADO_VOLVER_A_CPU;
    }

    if (strcmp(nombre, "MUTEX_LOCK") == 0) {
        mutex_lock(parametro1 ? parametro1 : "", pcb);
        if (pcb->estado == BLOCK)
            return SYSCALL_RESULTADO_BLOQUEAR;
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    if (strcmp(nombre, "MUTEX_UNLOCK") == 0) {
        mutex_unlock(parametro1 ? parametro1 : "", pcb);
        return SYSCALL_RESULTADO_VOLVER_A_CPU;
    }

    if (strcmp(nombre, "INIT_PROC") == 0) {
        const char* archivo = parametro1 ? parametro1 : "";
        uint32_t prioridad  = parametro2 ? (uint32_t)atoi(parametro2) : 0;
        crear_proceso_nuevo((char*)archivo, prioridad);
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    if (strcmp(nombre, "MEM_ALLOC") == 0) {
        uint32_t seg_id  = parametro1 ? (uint32_t)atoi(parametro1) : 0;
        uint32_t tamanio = parametro2 ? (uint32_t)atoi(parametro2) : 0;

        if (tamanio == 0) {
            log_warning(logger, "## (%u) MEM_ALLOC con tamaño 0, ignorando", pid);
            return SYSCALL_RESULTADO_CONTINUAR;
        }

        log_debug(logger, "MEM_ALLOC: intentando lock mutex_km_write");
        pthread_mutex_lock(&mutex_km_write);
        log_debug(logger, "MEM_ALLOC: mutex adquirido, enviando CREAR_SEGMENTO");

        /* Enviar CREAR_SEGMENTO a KM */
        t_paquete* pkt = crear_paquete(CREAR_SEGMENTO);
        agregar_a_paquete(pkt, &pid,     sizeof(uint32_t));
        agregar_a_paquete(pkt, &seg_id,  sizeof(uint32_t));
        agregar_a_paquete(pkt, &tamanio, sizeof(uint32_t));
        enviar_paquete(pkt, fd_kernel_memory);
        eliminar_paquete(pkt);

        log_debug(logger, "MEM_ALLOC: CREAR_SEGMENTO enviado, esperando respuesta de KM...");

        /* Leer respuesta - puede ser SOLICITAR_COMPACTACION o RESULTADO_CREAR_SEGMENTO */
        int cod_resp = leer_operacion_km_skip_async();
        log_debug(logger, "MEM_ALLOC: respuesta recibida de KM: cod_op=%d", cod_resp);

        if (cod_resp == SOLICITAR_COMPACTACION) {
            /* Consumir el paquete de SOLICITAR_COMPACTACION */
            t_list* params_comp = recibir_paquete(fd_kernel_memory);
            if (params_comp) list_destroy_and_destroy_elements(params_comp, free);

            log_info(logger, "## Inicio de compactación");

            /* Pausar la planificación: no se despacha ningún Proceso nuevo
               hasta que KM confirme el fin de la compactación. */
            pthread_mutex_lock(&mutex_planificacion);
            compactando = true;

            /* Desalojar todas las CPUs ocupadas salvo la que hizo el MEM_ALLOC
               (que ya devolvió su Proceso y sigue "ocupada" con él hasta que
               termine esta syscall). Esperamos a que todas queden libres. */
            int caller_socket = -1;
            t_cpu* caller = gestor_cpus_buscar_por_pid(pid);
            if (caller != NULL) caller_socket = caller->socket;

            gestor_cpus_desalojar_todas(caller_socket);
            gestor_cpus_esperar_todas_libres(caller_socket);

            /* Todas las CPUs desalojadas: confirmamos a KM que puede compactar. */
            t_paquete* conf = crear_paquete(CONFIRMAR_DESALOJO);
            agregar_int_a_paquete(conf, 1);
            enviar_paquete(conf, fd_kernel_memory);
            eliminar_paquete(conf);

            /* Esperar FIN_COMPACTACION */
            int cod_fin = leer_operacion_km_skip_async();
            if (cod_fin == FIN_COMPACTACION) {
                t_list* params_fin = recibir_paquete(fd_kernel_memory);
                if (params_fin) list_destroy_and_destroy_elements(params_fin, free);
                log_info(logger, "## Fin de compactación");
            }

            /* Reanudar la planificación. */
            compactando = false;
            pthread_mutex_unlock(&mutex_planificacion);

            /* La compactación consolidó la memoria: reintentar des-suspensiones. */
            mediano_plazo_notificar_memoria_disponible();

            /* Ahora viene RESULTADO_CREAR_SEGMENTO */
            cod_resp = leer_operacion_km_skip_async();
        }

        if (cod_resp == RESULTADO_CREAR_SEGMENTO) {
            t_list* campos = recibir_paquete(fd_kernel_memory);
            if (campos && list_size(campos) >= 2) {
                int resultado = *(int*)list_get(campos, 1);
                if (resultado == 1)
                    log_info(logger, "## (%u) MEM_ALLOC segmento %u exitoso", pid, seg_id);
                else
                    log_warning(logger, "## (%u) MEM_ALLOC segmento %u falló - sin memoria", pid, seg_id);
            }
            if (campos) list_destroy_and_destroy_elements(campos, free);
        } else {
            log_error(logger, "MEM_ALLOC: respuesta inesperada de KM: %d", cod_resp);
            int tam = 0; void* buf = recibir_buffer(&tam, fd_kernel_memory); free(buf);
        }

        pthread_mutex_unlock(&mutex_km_write);

        /* Consigna: las syscalls de memoria vuelven a la CPU que las llamó. */
        return SYSCALL_RESULTADO_VOLVER_A_CPU;
    }

    if (strcmp(nombre, "MEM_FREE") == 0) {
        uint32_t seg_id = parametro1 ? (uint32_t)atoi(parametro1) : 0;

        pthread_mutex_lock(&mutex_km_write);
        t_paquete* pkt = crear_paquete(ELIMINAR_SEGMENTO);
        agregar_a_paquete(pkt, &pid,    sizeof(uint32_t));
        agregar_a_paquete(pkt, &seg_id, sizeof(uint32_t));
        enviar_paquete(pkt, fd_kernel_memory);
        eliminar_paquete(pkt);
        pthread_mutex_unlock(&mutex_km_write);

        /* Se liberó memoria: puede haber lugar para des-suspender Procesos. */
        mediano_plazo_notificar_memoria_disponible();

        /* las syscalls de memoria vuelven a la CPU que las llamó. */
        return SYSCALL_RESULTADO_VOLVER_A_CPU;
    }

    if (strcmp(nombre, "EXIT") == 0) {
        pthread_mutex_lock(&mutex_km_write);
        t_paquete* pkt = crear_paquete(FINALIZAR_PROCESO_KM);
        agregar_a_paquete(pkt, &pid, sizeof(uint32_t));
        enviar_paquete(pkt, fd_kernel_memory);
        eliminar_paquete(pkt);
        pthread_mutex_unlock(&mutex_km_write);

        mediano_plazo_notificar_memoria_disponible();

        return SYSCALL_RESULTADO_FINALIZAR;
    }

    log_warning(logger, "Syscall %s desconocida (PID %u)", nombre, pid);
    return SYSCALL_RESULTADO_CONTINUAR;
}
