#include <syscall_handler.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <commons/log.h>
#include <utils/utils.h>

#include <gestor_procesos.h>
#include <mutex_manager.h>
#include <IoManager.h>
#include <planificador_largo_plazo.h>

extern t_log* logger;
extern int fd_kernel_memory;
extern pthread_mutex_t mutex_km_write;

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
        uint32_t dir_fisica = parametro1 ? (uint32_t)atoi(parametro1) : 0;
        uint32_t tamanio = parametro2 ? (uint32_t)atoi(parametro2) : 0;

        // 1. Pedir los bytes reales a Kernel Memory
        pthread_mutex_lock(&mutex_km_write);
        t_paquete* pkt = crear_paquete(LEER_MEMORIA);
        agregar_a_paquete(pkt, &pid, sizeof(uint32_t));
        agregar_a_paquete(pkt, &dir_fisica, sizeof(uint32_t));
        agregar_a_paquete(pkt, &tamanio, sizeof(uint32_t));
        enviar_paquete(pkt, fd_kernel_memory);
        eliminar_paquete(pkt);

        // 2. Esperar respuesta de KM (El pasamanos)
        int cod_op = recibir_operacion(fd_kernel_memory);
        char* texto_leido = NULL;
        if (cod_op == LEER_MEMORIA || cod_op == IO_FINALIZADA) { // Depende del enum que devuelva tu KM
            t_list* paquete_km = recibir_paquete(fd_kernel_memory);
            texto_leido = strdup((char*)list_get(paquete_km, 0));
            list_destroy_and_destroy_elements(paquete_km, free);
        }
        pthread_mutex_unlock(&mutex_km_write);

        // 3. Mandar el texto real a la consola IO
        pcb_cambiar_estado(pcb, BLOCK);
        io_manager_encolar_bloqueado("STDOUT", pcb, 0, 0, texto_leido);
        free(texto_leido);
        return SYSCALL_RESULTADO_BLOQUEAR;
    }

    if (strcmp(nombre, "STDIN") == 0) {
        uint32_t dir_fisica = parametro1 ? (uint32_t)atoi(parametro1) : 0;
        uint32_t tamanio = parametro2 ? (uint32_t)atoi(parametro2) : 0;
        
        pcb_cambiar_estado(pcb, BLOCK);
        // Le pasamos la dir_fisica a la función para que se la guarde
        io_manager_encolar_bloqueado("STDIN", pcb, tamanio, dir_fisica, NULL);
        return SYSCALL_RESULTADO_BLOQUEAR;
    }
    
    if (strcmp(nombre, "SLEEP") == 0) {
        int tiempo_ms = parametro1 ? atoi(parametro1) : 0;
        pcb_cambiar_estado(pcb, BLOCK);
        // Completamos los parámetros faltantes con 0
        io_manager_encolar_bloqueado("SLEEP", pcb, tiempo_ms, 0, NULL);
        return SYSCALL_RESULTADO_BLOQUEAR;
    }

    if (strcmp(nombre, "MUTEX_CREATE") == 0) {
        mutex_create(parametro1 ? parametro1 : "MUTEX_SIN_NOMBRE");
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    if (strcmp(nombre, "MUTEX_LOCK") == 0) {
        mutex_lock(parametro1 ? parametro1 : "", pcb);
        // Si el proceso quedó bloqueado (mutex ocupado), mutex_lock ya cambió su estado
        if (pcb->estado == BLOCK)
            return SYSCALL_RESULTADO_BLOQUEAR;
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    if (strcmp(nombre, "MUTEX_UNLOCK") == 0) {
        mutex_unlock(parametro1 ? parametro1 : "", pcb);
        return SYSCALL_RESULTADO_CONTINUAR;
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

        /* Enviar CREAR_SEGMENTO a KM */
        pthread_mutex_lock(&mutex_km_write);
        t_paquete* pkt = crear_paquete(CREAR_SEGMENTO);
        agregar_a_paquete(pkt, &pid,     sizeof(uint32_t));
        agregar_a_paquete(pkt, &seg_id,  sizeof(uint32_t));
        agregar_a_paquete(pkt, &tamanio, sizeof(uint32_t));
        enviar_paquete(pkt, fd_kernel_memory);
        eliminar_paquete(pkt);
        pthread_mutex_unlock(&mutex_km_write);

        /* Bloquear proceso hasta recibir RESULTADO_CREAR_SEGMENTO del listener */
        pcb_cambiar_estado(pcb, BLOCK);
        return SYSCALL_RESULTADO_BLOQUEAR;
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

        return SYSCALL_RESULTADO_CONTINUAR;
    }

    if (strcmp(nombre, "EXIT") == 0) {
        /* Notificar a KM para liberar segmentos */
        pthread_mutex_lock(&mutex_km_write);
        t_paquete* pkt = crear_paquete(FINALIZAR_PROCESO_KM);
        agregar_a_paquete(pkt, &pid, sizeof(uint32_t));
        enviar_paquete(pkt, fd_kernel_memory);
        eliminar_paquete(pkt);
        pthread_mutex_unlock(&mutex_km_write);

        return SYSCALL_RESULTADO_FINALIZAR;
    }

    log_warning(logger, "Syscall %s desconocida (PID %u)", nombre, pid);
    return SYSCALL_RESULTADO_CONTINUAR;
}
