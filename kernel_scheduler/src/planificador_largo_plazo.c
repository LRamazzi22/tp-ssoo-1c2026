#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <semaphore.h>
#include <poll.h>
#include <errno.h>

#include <commons/collections/list.h>
#include <commons/log.h>

#include <planificador_largo_plazo.h>
#include <planificador_corto_plazo.h>
#include <planificador_mediano_plazo.h>
#include <gestor_procesos.h>
#include <utils/utils.h>
#include <utils/protocol.h>

extern t_log* logger;
extern int fd_kernel_memory;
extern pthread_mutex_t mutex_km_write;

static t_list* cola_new;
t_list* cola_ready;

static pthread_mutex_t mutex_new = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_ready = PTHREAD_MUTEX_INITIALIZER;
sem_t sem_ready;

/* Se postea por cada Proceso que entra a NEW, para que el pasaje NEW → READY
   sea inmediato en vez de depender de un sondeo con sleep(). */
static sem_t sem_new;

static pthread_mutex_t mutex_bsod = PTHREAD_MUTEX_INITIALIZER;
static bool bsod_flag = false;

void iniciar_planificacion_largo_plazo() {
    cola_new = list_create();
    cola_ready = list_create();

    sem_init(&sem_ready, 0, 0);
    sem_init(&sem_new, 0, 0);
    gestor_procesos_inicializar();

    pthread_t hilo_new_to_ready;
    pthread_create(&hilo_new_to_ready, NULL, planificador_new_to_ready, NULL);
    pthread_detach(hilo_new_to_ready);

    pthread_t hilo_km;
    pthread_create(&hilo_km, NULL, planificador_kernel_memory_listener, NULL);
    pthread_detach(hilo_km);
}

/* Los Procesos inician sin memoria asignada, así que el pasaje NEW → READY no
   tiene ninguna limitación: apenas entra uno a NEW lo movemos a READY. */
void* planificador_new_to_ready(void* _unused) {
    (void)_unused;

    while (1) {
        sem_wait(&sem_new);

        pthread_mutex_lock(&mutex_bsod);
        bool bsod = bsod_flag;
        pthread_mutex_unlock(&mutex_bsod);
        if (bsod) break;

        pthread_mutex_lock(&mutex_new);
        t_pcb* pcb = list_is_empty(cola_new) ? NULL : list_remove(cola_new, 0);
        pthread_mutex_unlock(&mutex_new);

        if (pcb != NULL) {
            encolar_ready(pcb);
        }
    }
    return NULL;
}

static void finalizar_proceso(t_pcb* pcb, const char* motivo) {
    if (!pcb) return;
    pcb_cambiar_estado(pcb, EXIT_PROCESS);
    log_info(logger, "## (%u) finalizó su ejecución con motivo de %s", pcb->pid, motivo);
    mediano_plazo_lock_estados();
    gestor_procesos_eliminar(pcb->pid);
    pcb_destruir(pcb);
    mediano_plazo_unlock_estados();
}

/* Blue Screen of Death: se finalizan TODOS los Procesos del sistema, sin
   importar en qué estado estén (NEW, READY, EXEC, BLOCK, SUSP. BLOCK y
   SUSP. READY), y después el Kernel Scheduler termina con motivo BSOD. */
void finalizar_todos_los_procesos() {
    log_error(logger, "BSOD: finalizando todos los procesos por corrupción de memoria");

    pthread_mutex_lock(&mutex_bsod);
    bsod_flag = true;
    pthread_mutex_unlock(&mutex_bsod);

    /* Vaciar las colas primero, para que ningún planificador tome un PCB que
       estamos por liberar. */
    pthread_mutex_lock(&mutex_new);
    while (!list_is_empty(cola_new)) list_remove(cola_new, 0);
    pthread_mutex_unlock(&mutex_new);

    pthread_mutex_lock(&mutex_ready);
    while (!list_is_empty(cola_ready)) list_remove(cola_ready, 0);
    pthread_mutex_unlock(&mutex_ready);

    t_list* suspendidos = mediano_plazo_extraer_suspendidos();
    list_destroy(suspendidos);

    /* Ahora sí: finalizar todos los Procesos vivos del sistema. Recorremos el
       registro global y no las colas, porque los que están en EXEC, BLOCK o
       SUSP. BLOCK no pertenecen a ninguna de ellas. */
    t_list* todos = gestor_procesos_listar();
    for (int i = 0; i < list_size(todos); i++) {
        finalizar_proceso(list_get(todos, i), "BSOD");
    }
    list_destroy(todos);
}

void* planificador_kernel_memory_listener(void* _unused) {
    (void)_unused;

    while (1) {
        struct pollfd espera = { .fd = fd_kernel_memory, .events = POLLIN, .revents = 0 };
        int r = poll(&espera, 1, -1);
        if (r < 0) {
            if (errno == EINTR) continue;
            log_error(logger, "Listener de Kernel Memory: poll falló (%s)", strerror(errno));
            break;
        }
        if (espera.revents & (POLLHUP | POLLERR | POLLNVAL)) {
            log_error(logger, "Se perdió la conexión con Kernel Memory");
            break;
        }
        if (!(espera.revents & POLLIN)) continue;

        bool procesado = false;
        pthread_mutex_lock(&mutex_km_write);

        struct pollfd chequeo = { .fd = fd_kernel_memory, .events = POLLIN, .revents = 0 };
        if (poll(&chequeo, 1, 0) > 0 && (chequeo.revents & POLLIN)) {
            procesado = true;
            int cod = recibir_operacion(fd_kernel_memory);

            if (cod == NUEVA_MEMORIA_DISPONIBLE) {
                int tam = 0;
                void* buf = recibir_buffer(&tam, fd_kernel_memory);
                free(buf);
                pthread_mutex_unlock(&mutex_km_write);
                log_info(logger, "## Kernel Memory notificó nueva memoria disponible");
                /* Se agregó un Memory Stick: reintentar des-suspensiones. */
                mediano_plazo_notificar_memoria_disponible();
                continue;
            }

            if (cod == MEMORIA_CORRUPTA) {
                int tam = 0;
                void* buf = recibir_buffer(&tam, fd_kernel_memory);
                free(buf);
                pthread_mutex_unlock(&mutex_km_write);
                log_error(logger, "BSOD: Kernel Memory reportó corrupción de memoria");
                finalizar_todos_los_procesos();
                log_error(logger, "Kernel Scheduler finalizado con motivo de Blue Screen of Death (BSOD)");
                _exit(EXIT_FAILURE);
            }

            if (cod == -1) {
                pthread_mutex_unlock(&mutex_km_write);
                log_error(logger, "Se perdió la conexión con Kernel Memory");
                break;
            }

            log_warning(logger, "Listener de Kernel Memory: mensaje asincrónico inesperado (%d)", cod);
            int tam = 0;
            void* buf = recibir_buffer(&tam, fd_kernel_memory);
            free(buf);
        }

        pthread_mutex_unlock(&mutex_km_write);

        /* Si no leímos nada es porque los datos eran para una operación
           sincrónica: cedemos un instante para no girar en vacío. */
        if (!procesado) usleep(5000);
    }
    return NULL;
}

uint32_t crear_proceso_nuevo(char* path_instrucciones, uint32_t prioridad) {
    uint32_t pid = gestor_procesos_proximo_pid();
    t_pcb* nuevo_pcb = pcb_crear(pid, prioridad);
    if (!nuevo_pcb) return UINT32_MAX;

    gestor_procesos_registrar(nuevo_pcb);

    log_info(logger, "## (%u) Se crea el proceso - Estado: %s", nuevo_pcb->pid, pcb_nombre_estado(nuevo_pcb->estado));

    // Registrar en Kernel Memory
    pthread_mutex_lock(&mutex_km_write);
    t_paquete* pkt = crear_paquete(REGISTRAR_PROCESO);
    agregar_int_a_paquete(pkt, (int)pid);
    agregar_a_paquete(pkt, path_instrucciones, strlen(path_instrucciones) + 1);
    enviar_paquete(pkt, fd_kernel_memory);
    eliminar_paquete(pkt);
    pthread_mutex_unlock(&mutex_km_write);

    pthread_mutex_lock(&mutex_new);
    list_add(cola_new, nuevo_pcb);
    pthread_mutex_unlock(&mutex_new);
    sem_post(&sem_new);

    return pid;
}

void encolar_ready(t_pcb* pcb) {
    if (pcb == NULL) return;

    pthread_mutex_lock(&mutex_ready);
    list_add(cola_ready, pcb);
    pthread_mutex_unlock(&mutex_ready);

    pcb_cambiar_estado(pcb, READY);
    sem_post(&sem_ready);

    // En CMN con desalojo entre colas: evaluar si este Proceso debe desalojar
    // a alguna CPU que esté ejecutando un Proceso menos prioritario.
    evaluar_desalojo_por_prioridad(pcb);
}

/* Reencola al principio de READY. Se usa para los Procesos desalojados por
   una compactación, que la consigna indica deben quedar al frente de la cola. */
void encolar_ready_al_frente(t_pcb* pcb) {
    if (pcb == NULL) return;

    pthread_mutex_lock(&mutex_ready);
    list_add_in_index(cola_ready, 0, pcb);
    pthread_mutex_unlock(&mutex_ready);

    pcb_cambiar_estado(pcb, READY);
    sem_post(&sem_ready);
}
