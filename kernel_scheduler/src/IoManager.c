#include <IoManager.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <commons/log.h>
#include <commons/collections/list.h>
#include <commons/collections/queue.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <utils/utils.h>
#include <gestor_procesos.h>
#include <planificador_corto_plazo.h>
#include <planificador_mediano_plazo.h>

extern t_log* logger;
extern t_list* cola_ready;
extern pthread_mutex_t mutex_ready;
#include <semaphore.h>

extern sem_t sem_ready;
extern pthread_mutex_t mutex_km_write;
extern int fd_kernel_memory;

typedef struct {
    int socket_fd;
    bool ocupada;
    uint32_t pid_asignado;
    uint32_t dir_fisica; 
    uint32_t tamanio;
} t_interfaz_io;

typedef struct {
    char tipo[16];
    t_list* interfaces;
    t_queue* procesos_esperando;
    pthread_mutex_t mutex;
} t_grupo_io;

typedef struct {
    t_pcb* pcb;
    int parametro_entero;
    uint32_t dir_fisica;
    char* parametro_texto;
} t_pedido_io;

static t_list* grupos_io = NULL;
static pthread_mutex_t mutex_grupos = PTHREAD_MUTEX_INITIALIZER;

void io_manager_inicializar(void) {
    pthread_mutex_lock(&mutex_grupos);
    if (grupos_io == NULL) {
        grupos_io = list_create();
    }
    pthread_mutex_unlock(&mutex_grupos);
}

static t_grupo_io* buscar_o_crear_grupo(const char* tipo) {
    pthread_mutex_lock(&mutex_grupos);
    if (grupos_io == NULL) {
        grupos_io = list_create();
    }

    for (int i = 0; i < list_size(grupos_io); i++) {
        t_grupo_io* g = list_get(grupos_io, i);
        if (strcmp(g->tipo, tipo) == 0) {
            pthread_mutex_unlock(&mutex_grupos);
            return g;
        }
    }

    t_grupo_io* nuevo = malloc(sizeof(t_grupo_io));
    strncpy(nuevo->tipo, tipo, sizeof(nuevo->tipo) - 1);
    nuevo->tipo[sizeof(nuevo->tipo) - 1] = '\0';
    nuevo->interfaces = list_create();
    nuevo->procesos_esperando = queue_create();
    pthread_mutex_init(&nuevo->mutex, NULL);
    list_add(grupos_io, nuevo);

    pthread_mutex_unlock(&mutex_grupos);
    return nuevo;
}

static t_interfaz_io* buscar_interfaz_libre(t_grupo_io* grupo) {
    for (int i = 0; i < list_size(grupo->interfaces); i++) {
        t_interfaz_io* iface = list_get(grupo->interfaces, i);
        if (!iface->ocupada) {
            return iface;
        }
    }
    return NULL;
}

static t_interfaz_io* buscar_interfaz_por_socket(t_grupo_io* grupo, int socket_fd) {
    for (int i = 0; i < list_size(grupo->interfaces); i++) {
        t_interfaz_io* iface = list_get(grupo->interfaces, i);
        if (iface->socket_fd == socket_fd) {
            return iface;
        }
    }
    return NULL;
}

// Le mandamos el pedido a la interfaz y la marcamos como ocupada
static void enviar_pedido_a_io(t_grupo_io* grupo, t_interfaz_io* iface, t_pedido_io* pedido) {
    iface->ocupada = true;
    iface->pid_asignado = pedido->pcb->pid;
    iface->dir_fisica = pedido->dir_fisica;       
    iface->tamanio = pedido->parametro_entero;

    t_paquete* paquete = crear_paquete(OPERACION_IO);
    agregar_int_a_paquete(paquete, (int)pedido->pcb->pid);

    if (strcmp(grupo->tipo, "STDOUT") == 0 && pedido->parametro_texto != NULL) {
        agregar_string_a_paquete(paquete, pedido->parametro_texto);
    } else {
        agregar_int_a_paquete(paquete, pedido->parametro_entero);
    }

    enviar_paquete(paquete, iface->socket_fd);
    eliminar_paquete(paquete);

    log_info(logger, "## (%u) - Enviada petición a IO %s", pedido->pcb->pid, grupo->tipo);
}

static void mover_a_ready(t_pcb* pcb) {
    pcb_cambiar_estado(pcb, READY);
    pthread_mutex_lock(&mutex_ready);
    list_add(cola_ready, pcb);
    pthread_mutex_unlock(&mutex_ready);
    sem_post(&sem_ready);

    /* Un proceso que vuelve de IO puede tener mayor prioridad que el que está
       ejecutando: evaluar el desalojo por cola más prioritaria (CMN con
       QUEUE_PREEMPTION). Sin esto, un proceso de prioridad alta que retorna de
       IO espera al quantum del que corre en vez de desalojarlo. */
    notificar_cambio_prioridad(pcb);
}

/* Fin de bloqueo por IO: si el Proceso se suspendió mientras esperaba, pasa a
   SUSP.READY (y se des-suspenderá restaurando su memoria de SWAP antes de
   volver a ejecutar); si no, vuelve a READY normal. Es CRÍTICO pasar por acá y
   no llamar a mover_a_ready() directo: si no, un Proceso suspendido volvería a
   READY con su memoria en SWAP → segfault "segmento no existe". */
static void finalizar_bloqueo_io(t_pcb* pcb, uint32_t pid) {
    if (mediano_plazo_fin_bloqueo(pcb)) {
        log_info(logger, "## (%u) finalizó IO y pasa a SUSP. READY", pid);
    } else {
        log_info(logger, "## (%u) finalizó IO y pasa a READY", pid);
        mover_a_ready(pcb);
    }
}

void io_manager_encolar_bloqueado(char* tipo, t_pcb* pcb, int parametro_extra,uint32_t dir_fisica, char* parametro_str) {
    t_grupo_io* grupo = buscar_o_crear_grupo(tipo);

    t_pedido_io* pedido = malloc(sizeof(t_pedido_io));
    pedido->pcb = pcb;
    pedido->parametro_entero = parametro_extra;
    pedido->dir_fisica = dir_fisica;
    pedido->parametro_texto = parametro_str ? strdup(parametro_str) : NULL;

    pthread_mutex_lock(&grupo->mutex);
    t_interfaz_io* libre = buscar_interfaz_libre(grupo);
    if (libre != NULL) {
        enviar_pedido_a_io(grupo, libre, pedido);
        free(pedido->parametro_texto);
        free(pedido);
    } else {
        // Todas ocupadas, se queda esperando
        queue_push(grupo->procesos_esperando, pedido);
        log_info(logger, "## (%u) - Sin IO %s disponible, queda en cola del recurso", pcb->pid, tipo);
    }
    pthread_mutex_unlock(&grupo->mutex);
}

void io_manager_registrar(char* tipo, int socket_fd) {
    t_grupo_io* grupo = buscar_o_crear_grupo(tipo);

    t_interfaz_io* nueva = malloc(sizeof(t_interfaz_io));
    nueva->socket_fd = socket_fd;
    nueva->ocupada = false;
    nueva->pid_asignado = 0;

    pthread_mutex_lock(&grupo->mutex);
    list_add(grupo->interfaces, nueva);

    // Si había alguien esperando este tipo de IO, lo despachamos ya
    if (!queue_is_empty(grupo->procesos_esperando)) {
        t_pedido_io* pedido = queue_pop(grupo->procesos_esperando);
        enviar_pedido_a_io(grupo, nueva, pedido);
        free(pedido->parametro_texto);
        free(pedido);
    }
    pthread_mutex_unlock(&grupo->mutex);
}

void io_manager_quitar_de_colas_de_espera(t_pcb* pcb) {
    if (pcb == NULL) return;

    pthread_mutex_lock(&mutex_grupos);
    if (grupos_io == NULL) {
        pthread_mutex_unlock(&mutex_grupos);
        return;
    }

    for (int i = 0; i < list_size(grupos_io); i++) {
        t_grupo_io* g = list_get(grupos_io, i);
        pthread_mutex_lock(&g->mutex);
        t_queue* nueva = queue_create();
        while (!queue_is_empty(g->procesos_esperando)) {
            t_pedido_io* p = queue_pop(g->procesos_esperando);
            if (p->pcb == pcb) {
                free(p->parametro_texto);
                free(p);
            } else {
                queue_push(nueva, p);
            }
        }
        queue_destroy(g->procesos_esperando);
        g->procesos_esperando = nueva;
        pthread_mutex_unlock(&g->mutex);
    }
    pthread_mutex_unlock(&mutex_grupos);
}

void io_manager_atender_respuestas(char* tipo, int socket_fd) {
    t_grupo_io* grupo = buscar_o_crear_grupo(tipo);

    while (1) {
        int cod_op = recibir_operacion(socket_fd);
        if (cod_op <= 0) {
            log_warning(logger, "Se desconectó la IO %s", tipo);

            pthread_mutex_lock(&grupo->mutex);
            t_interfaz_io* iface = buscar_interfaz_por_socket(grupo, socket_fd);
            if (iface != NULL) {
                list_remove_element(grupo->interfaces, iface);
                free(iface);
            }
            pthread_mutex_unlock(&grupo->mutex);
            break;
        }

        if (cod_op != IO_FINALIZADA) {
            log_warning(logger, "Código de operación raro desde IO %s: %d", tipo, cod_op);
            continue;
        }

        uint32_t pid_finalizado = 0;
        uint32_t dir_fisica_guardada = 0;
        uint32_t tamanio_guardado = 0;
        char* texto_leido = NULL;

        pthread_mutex_lock(&grupo->mutex);
        t_interfaz_io* iface = buscar_interfaz_por_socket(grupo, socket_fd);
        if (iface != NULL) {
            pid_finalizado = iface->pid_asignado;
            dir_fisica_guardada = iface->dir_fisica; // Rescatamos los datos
            tamanio_guardado = iface->tamanio;       // Rescatamos los datos
            // OJO: NO liberamos la interfaz acá. Si la marcáramos libre antes de
            // leer el texto del STDIN (recibir_paquete, más abajo) y escribirlo en
            // KM, el hilo del syscall_handler podría tomarla con buscar_interfaz_libre
            // y mandar otra petición por el MISMO socket → se desincroniza el framing
            // y se cruzan pid/dir entre peticiones. Se libera al final, atómico.
        }
        pthread_mutex_unlock(&grupo->mutex);

        // Si era STDIN, leemos el paquete Y SE LO MANDAMOS A KM
        if (strcmp(tipo, "STDIN") == 0) {
            /* La IO manda [int cantidad][cantidad bytes], con el relleno de '\0'
               incluido. Copiamos por tamaño y no con strdup: el contenido puede
               tener '\0' en el medio y necesitamos los tamanio_guardado bytes
               completos para escribirlos en memoria. */
            t_list* paquete = recibir_paquete(socket_fd);
            if (paquete != NULL && list_size(paquete) >= 2) {
                uint32_t cantidad = *(uint32_t*)list_get(paquete, 0);
                if (cantidad > tamanio_guardado) cantidad = tamanio_guardado;

                texto_leido = calloc(tamanio_guardado > 0 ? tamanio_guardado : 1, 1);
                memcpy(texto_leido, list_get(paquete, 1), cantidad);
                list_destroy_and_destroy_elements(paquete, free);

                // Mandamos a escribir a la memoria y esperamos confirmación
                pthread_mutex_lock(&mutex_km_write);
                t_paquete* pkt = crear_paquete(ESCRIBIR_MEMORIA);
                agregar_a_paquete(pkt, &pid_finalizado, sizeof(uint32_t));
                agregar_a_paquete(pkt, &dir_fisica_guardada, sizeof(uint32_t));
                agregar_a_paquete(pkt, &tamanio_guardado, sizeof(uint32_t));
                agregar_a_paquete(pkt, texto_leido, tamanio_guardado);
                enviar_paquete(pkt, fd_kernel_memory);
                eliminar_paquete(pkt);

                // Esperar confirmación de KM
                int cod_resp = recibir_operacion(fd_kernel_memory);
                if (cod_resp == IO_FINALIZADA) {
                    int tam_resp = 0;
                    void* buf_resp = recibir_buffer(&tam_resp, fd_kernel_memory);
                    free(buf_resp);
                }
                pthread_mutex_unlock(&mutex_km_write);
            } else {
                log_error(logger, "## (%u) Respuesta de STDIN inválida, se desbloquea igual", pid_finalizado);
                if (paquete) list_destroy_and_destroy_elements(paquete, free);
            }

            /* Se desbloquea SIEMPRE, aunque la respuesta haya venido mal: si no,
               el Proceso quedaría bloqueado para siempre. */
            t_pcb* pcb = buscar_pcb_por_pid(pid_finalizado);
            if (pcb != NULL) {
                finalizar_bloqueo_io(pcb, pid_finalizado);
            }
        } else {
            // SÓLO STDOUT y SLEEP pasan a READY inmediatamente acá
            t_pcb* pcb = buscar_pcb_por_pid(pid_finalizado);
            if (pcb != NULL) {
                finalizar_bloqueo_io(pcb, pid_finalizado);
            }
        }
        
        free(texto_leido);

        pthread_mutex_lock(&grupo->mutex);
        iface = buscar_interfaz_por_socket(grupo, socket_fd);
        if (iface != NULL) {
            if (!queue_is_empty(grupo->procesos_esperando)) {
                t_pedido_io* siguiente = queue_pop(grupo->procesos_esperando);
                enviar_pedido_a_io(grupo, iface, siguiente);
                free(siguiente->parametro_texto);
                free(siguiente);
            } else {
                iface->ocupada = false;
                iface->pid_asignado = 0;
            }
        }
        pthread_mutex_unlock(&grupo->mutex);
    }
}