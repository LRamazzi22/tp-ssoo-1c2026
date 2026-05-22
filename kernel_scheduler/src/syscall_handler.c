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

t_resultado_syscall syscall_handler_procesar(uint32_t pid,
                                             const char* nombre,
                                             const char* parametro1,
                                             const char* parametro2) {
    if (nombre == NULL) {
        log_error(logger, "Llegó una syscall sin nombre del PID %u", pid);
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    log_info(logger, "## (%u) - Solicitó syscall: %s", pid, nombre);

    t_pcb* pcb = buscar_pcb_por_pid(pid);
    if (pcb == NULL) {
        log_error(logger, "PID %u no aparece en la tabla, no puedo procesar %s", pid, nombre);
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    // IO: mando el pedido al manager y bloqueo el proceso
    if (strcmp(nombre, "SLEEP") == 0) {
        int tiempo_ms = parametro1 ? atoi(parametro1) : 0;
        pcb_cambiar_estado(pcb, BLOCK);
        io_manager_encolar_bloqueado("SLEEP", pcb, tiempo_ms, NULL);
        return SYSCALL_RESULTADO_BLOQUEAR;
    }

    if (strcmp(nombre, "STDOUT") == 0) {
        // En CP2 todavía no tenemos memoria, mandamos un texto armado con los registros
        char texto[128];
        snprintf(texto, sizeof(texto), "%s %s",
                 parametro1 ? parametro1 : "",
                 parametro2 ? parametro2 : "");
        pcb_cambiar_estado(pcb, BLOCK);
        io_manager_encolar_bloqueado("STDOUT", pcb, 0, texto);
        return SYSCALL_RESULTADO_BLOQUEAR;
    }

    if (strcmp(nombre, "STDIN") == 0) {
        int tamanio = parametro2 ? atoi(parametro2) : 0;
        pcb_cambiar_estado(pcb, BLOCK);
        io_manager_encolar_bloqueado("STDIN", pcb, tamanio, NULL);
        return SYSCALL_RESULTADO_BLOQUEAR;
    }

    // Mutex
    if (strcmp(nombre, "MUTEX_CREATE") == 0) {
        mutex_manager_crear(pid, parametro1 ? parametro1 : "MUTEX_SIN_NOMBRE");
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    if (strcmp(nombre, "MUTEX_LOCK") == 0) {
        bool obtenido = mutex_manager_lock(pcb, parametro1 ? parametro1 : "");
        if (!obtenido) {
            // El mutex estaba tomado, el proceso queda esperando en la cola del mutex
            pcb_cambiar_estado(pcb, BLOCK);
            return SYSCALL_RESULTADO_BLOQUEAR;
        }
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    if (strcmp(nombre, "MUTEX_UNLOCK") == 0) {
        mutex_manager_unlock(pid, parametro1 ? parametro1 : "");
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    // Disparar otro proceso
    if (strcmp(nombre, "INIT_PROC") == 0) {
        const char* archivo = parametro1 ? parametro1 : "";
        uint32_t prioridad = parametro2 ? (uint32_t)atoi(parametro2) : 0;
        crear_proceso_nuevo((char*)archivo, prioridad);
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    // Memoria todavía no implementada en CP2, le contestamos OK y seguimos
    if (strcmp(nombre, "MEM_ALLOC") == 0 || strcmp(nombre, "MEM_FREE") == 0) {
        log_info(logger, "## (%u) - %s respondida con OK", pid, nombre);
        return SYSCALL_RESULTADO_CONTINUAR;
    }

    if (strcmp(nombre, "EXIT") == 0) {
        return SYSCALL_RESULTADO_FINALIZAR;
    }

    log_warning(logger, "Syscall %s desconocida (PID %u)", nombre, pid);
    return SYSCALL_RESULTADO_CONTINUAR;
}
