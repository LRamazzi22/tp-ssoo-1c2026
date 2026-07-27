#include "conexiones.h"
#include "main.h"
#include <utils/utils.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

char* instruccion_a_decodificar = NULL;

int atender_kernel_memory(void) {
    int kernel_fd = cpu_cliente_kernel_memory;
    if (kernel_fd < 0) {
        log_error(logger, "No hay conexion con Kernel Memory");
        return -1;
    }

    int cod_op = recibir_operacion(kernel_fd);

    if (cod_op == -1) {
        log_error(logger, "Kernel Memory se desconecto");
        return -1;
    }

    if (cod_op != RESPUESTA_INSTRUCCION) {
        log_warning(logger, "Operacion inesperada de Kernel Memory: %d", cod_op);
        return -1;
    }

    int tamanio_buffer = 0;
    void* buffer = recibir_buffer(&tamanio_buffer, kernel_fd);
    if (buffer == NULL) {
        log_error(logger, "No se pudo recibir buffer de Kernel Memory");
        return -1;
    }

    int desplazamiento = 0;
    int tam_string = 0;
    memcpy(&tam_string, buffer + desplazamiento, sizeof(int));
    desplazamiento += sizeof(int);

    if (tam_string <= 0 || tam_string > 1024) {
        log_error(logger, "Tamaño de instruccion invalido recibido: %d", tam_string);
        free(buffer);
        return -1;
    }

    char* instruccion = malloc(tam_string + 1);
    memcpy(instruccion, buffer + desplazamiento, tam_string);
    instruccion[tam_string] = '\0';
    free(buffer);

    if (instruccion_a_decodificar != NULL) {
        free(instruccion_a_decodificar);
    }
    instruccion_a_decodificar = instruccion;

    log_debug(logger, "Instrucción recibida: %s", instruccion_a_decodificar);
    return 0;
}

int check_interrupt(void) {
    int op = 0;
    ssize_t n = recv(cpu_cliente_kernel_scheduler, &op, sizeof(int), MSG_DONTWAIT | MSG_PEEK);

    if (n == 0) {
        return -1;
    }
    if (n != (ssize_t)sizeof(int)) {
        return 0;   // -1/EAGAIN: todavía no hay interrupción, normal
    }

    if (op != INTERRUPCION_QUANTUM && op != INTERRUPCION_REQUEST) {
        return 0;
    }

    int tipo_interrupcion = op;

    if (recv(cpu_cliente_kernel_scheduler, &op, sizeof(int), MSG_WAITALL) != (ssize_t)sizeof(int)) {
        return 0;
    }

    /* El Kernel Scheduler manda [int tam_buffer][int tam_campo][int pid]. */
    uint32_t pid_interrumpido = 0;
    bool tiene_pid = false;

    int tamanio = 0;
    if (recv(cpu_cliente_kernel_scheduler, &tamanio, sizeof(int), MSG_WAITALL) > 0 && tamanio > 0) {
        void* payload = malloc(tamanio);
        if (recv(cpu_cliente_kernel_scheduler, payload, tamanio, MSG_WAITALL) == tamanio &&
            tamanio >= (int)(2 * sizeof(int))) {
            int valor = 0;
            memcpy(&valor, (char*)payload + sizeof(int), sizeof(int));
            pid_interrumpido = (uint32_t)valor;
            tiene_pid = true;
        }
        free(payload);
    }

    if (tiene_pid && pid_interrumpido != pid_en_ejecucion) {
        log_debug(logger, "Interrupción descartada: era para el PID %u y se está ejecutando el %u",
                  pid_interrumpido, pid_en_ejecucion);
        return 0;
    }

    log_info(logger, "## Interrupción recibida");

    if (tipo_interrupcion == INTERRUPCION_QUANTUM)
        return 2; // fin de quantum
    return 1; // desalojo por prioridad
}

/* ── Mapa de Memory Sticks (conexión directa CPU → Memory Stick) ───── */

t_stick_conn* cpu_sticks = NULL;
int cpu_cant_sticks = 0;
static char cpu_id[64] = {0};   // Identificador de esta CPU (para el handshake a los sticks)

/* Devuelve el stick que contiene la dirección física global `dir`, o NULL. */
static t_stick_conn* buscar_stick(uint32_t dir) {
    for (int i = 0; i < cpu_cant_sticks; i++) {
        t_stick_conn* s = &cpu_sticks[i];
        if (dir >= s->base_global && dir < s->base_global + s->tamanio)
            return s;
    }
    return NULL;
}

static bool stick_ya_conectado(uint32_t base_global) {
    for (int i = 0; i < cpu_cant_sticks; i++)
        if (cpu_sticks[i].base_global == base_global && cpu_sticks[i].fd >= 0)
            return true;
    return false;
}

static int solicitar_mapa_y_conectar(void) {
    if (cpu_cliente_kernel_memory < 0) {
        log_error(logger, "sticks: sin conexion a Kernel Memory");
        return -1;
    }

    // 1. Pedir el mapa de Memory Sticks a Kernel Memory
    t_paquete* pkt = crear_paquete(INFO_MEMORIA);
    agregar_int_a_paquete(pkt, 0);
    enviar_paquete(pkt, cpu_cliente_kernel_memory);
    eliminar_paquete(pkt);

    int cod_op = recibir_operacion(cpu_cliente_kernel_memory);
    if (cod_op != INFO_MEMORIA) {
        log_error(logger, "sticks: respuesta inesperada de KM (%d)", cod_op);
        return -1;
    }

    // 2. Parsear el mapa: [cant] y por stick [base_global][tamanio][ip][puerto]
    t_list* campos = recibir_paquete(cpu_cliente_kernel_memory);
    if (campos == NULL || list_size(campos) < 1) {
        log_error(logger, "sticks: mapa de memoria vacio o invalido");
        if (campos) list_destroy_and_destroy_elements(campos, free);
        return -1;
    }

    int cant = *(int*)list_get(campos, 0);

    // 3. Conectar a cada Memory Stick que todavía no conozcamos
    int nuevos = 0;
    for (int i = 0; i < cant; i++) {
        int idx = 1 + i * 4;
        uint32_t base_global = *(uint32_t*)list_get(campos, idx);
        uint32_t tamanio     = *(uint32_t*)list_get(campos, idx + 1);
        char*    ip          = (char*)list_get(campos, idx + 2);
        char*    puerto      = (char*)list_get(campos, idx + 3);

        if (stick_ya_conectado(base_global))
            continue;

        int fd = crear_conexion(logger, ip, puerto);
        if (fd == -1) {
            log_error(logger, "sticks: no se pudo conectar al Memory Stick %s:%s", ip, puerto);
            continue;
        }
        if (enviar_handshake(fd, MODULO_CPU, cpu_id) == -1) {
            log_error(logger, "sticks: handshake fallido con Memory Stick %s:%s", ip, puerto);
            liberar_conexion(fd);
            continue;
        }

        cpu_sticks = realloc(cpu_sticks, (cpu_cant_sticks + 1) * sizeof(t_stick_conn));
        cpu_sticks[cpu_cant_sticks].base_global = base_global;
        cpu_sticks[cpu_cant_sticks].tamanio     = tamanio;
        cpu_sticks[cpu_cant_sticks].fd          = fd;
        cpu_cant_sticks++;
        nuevos++;

        log_info(logger, "## Conectado a Memory Stick %s:%s (base_global:%u, tamanio:%u)",
                 ip, puerto, base_global, tamanio);
    }

    list_destroy_and_destroy_elements(campos, free);
    if (nuevos > 0)
        log_info(logger, "## CPU conectada a %d Memory Stick(s) en total", cpu_cant_sticks);
    return 0;
}

int cpu_conectar_sticks(const char* mi_id) {
    strncpy(cpu_id, mi_id, sizeof(cpu_id) - 1);
    cpu_id[sizeof(cpu_id) - 1] = '\0';
    return solicitar_mapa_y_conectar();
}

// Busca el stick de `dir`; si no lo encuentra, re-pide el mapa a KM y reintenta una vez. 
static t_stick_conn* buscar_stick_o_refrescar(uint32_t dir) {
    t_stick_conn* s = buscar_stick(dir);
    if (s != NULL) return s;
    log_debug(logger, "sticks: dir_fisica %u sin stick conocido, refrescando mapa", dir);
    solicitar_mapa_y_conectar();
    return buscar_stick(dir);
}

int leer_memoria_fisica(uint32_t dir_fisica, uint32_t tamanio, void* destino) {
    // Puede abarcar varios Memory Sticks: partimos por rango físico.
    uint32_t restante = tamanio;
    uint32_t desp = 0;

    while (restante > 0) {
        uint32_t dir = dir_fisica + desp;
        t_stick_conn* stick = buscar_stick_o_refrescar(dir);
        if (stick == NULL) {
            log_error(logger, "leer_memoria_fisica: sin Memory Stick para dir_fisica %u", dir);
            return -1;
        }

        uint32_t dir_local = dir - stick->base_global;
        uint32_t disponibles = stick->tamanio - dir_local;
        uint32_t chunk = (restante < disponibles) ? restante : disponibles;

        t_paquete* pkt = crear_paquete(LEER_MEMORIA);
        agregar_a_paquete(pkt, &dir_local, sizeof(uint32_t));
        agregar_a_paquete(pkt, &chunk, sizeof(uint32_t));
        enviar_paquete(pkt, stick->fd);
        eliminar_paquete(pkt);

        int cod_op = recibir_operacion(stick->fd);
        if (cod_op != IO_FINALIZADA) {
            log_error(logger, "leer_memoria_fisica: respuesta inesperada del Memory Stick (%d)", cod_op);
            return -1;
        }

        int tam_buf = 0;
        void* buf = recibir_buffer(&tam_buf, stick->fd);
        // El stick responde [int tamanio][bytes]
        if (buf == NULL || tam_buf < (int)(sizeof(int) + chunk)) {
            log_error(logger, "leer_memoria_fisica: buffer invalido (tam=%d, esperado>=%zu)",
                      tam_buf, sizeof(int) + chunk);
            free(buf);
            return -1;
        }
        memcpy((char*)destino + desp, (char*)buf + sizeof(int), chunk);
        free(buf);

        desp     += chunk;
        restante -= chunk;
    }

    // Log obligatorio de lectura de memoria (consigna: sección MMU/CPU)
    uint32_t valor = 0;
    memcpy(&valor, destino, (tamanio < sizeof(uint32_t)) ? tamanio : sizeof(uint32_t));
    log_info(logger, "PID: %u - Acción: LEER - Dirección Física: %u - Valor: %u",
             pid_en_ejecucion, dir_fisica, valor);
    return 0;
}

int escribir_memoria_fisica(uint32_t dir_fisica, uint32_t tamanio, const void* origen) {
    // Puede abarcar varios Memory Sticks: partimos por rango físico.
    uint32_t restante = tamanio;
    uint32_t desp = 0;

    while (restante > 0) {
        uint32_t dir = dir_fisica + desp;
        t_stick_conn* stick = buscar_stick_o_refrescar(dir);
        if (stick == NULL) {
            log_error(logger, "escribir_memoria_fisica: sin Memory Stick para dir_fisica %u", dir);
            return -1;
        }

        uint32_t dir_local = dir - stick->base_global;
        uint32_t disponibles = stick->tamanio - dir_local;
        uint32_t chunk = (restante < disponibles) ? restante : disponibles;

        t_paquete* pkt = crear_paquete(ESCRIBIR_MEMORIA);
        agregar_a_paquete(pkt, &dir_local, sizeof(uint32_t));
        agregar_a_paquete(pkt, &chunk, sizeof(uint32_t));
        agregar_a_paquete(pkt, (char*)origen + desp, chunk);
        enviar_paquete(pkt, stick->fd);
        eliminar_paquete(pkt);

        int cod_op = recibir_operacion(stick->fd);
        if (cod_op != IO_FINALIZADA) {
            log_error(logger, "escribir_memoria_fisica: respuesta inesperada del Memory Stick (%d)", cod_op);
            return -1;
        }

        int tam_buf = 0;
        void* buf = recibir_buffer(&tam_buf, stick->fd);
        free(buf);

        desp     += chunk;
        restante -= chunk;
    }

    // Log obligatorio de escritura de memoria (consigna: sección MMU/CPU)
    uint32_t valor = 0;
    memcpy(&valor, origen, (tamanio < sizeof(uint32_t)) ? tamanio : sizeof(uint32_t));
    log_info(logger, "PID: %u - Acción: ESCRIBIR - Dirección Física: %u - Valor: %u",
             pid_en_ejecucion, dir_fisica, valor);
    return 0;
}