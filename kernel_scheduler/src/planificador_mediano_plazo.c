#include <planificador_mediano_plazo.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <time.h>
#include <semaphore.h>
#include <commons/collections/list.h>
#include <commons/log.h>
#include <utils/utils.h>
#include <utils/protocol.h>

#include <planificador_largo_plazo.h>
#include <planificador_corto_plazo.h>
#include <syscall_handler.h>
#include <gestor_procesos.h>

extern t_log* logger;
extern int fd_kernel_memory;
extern pthread_mutex_t mutex_km_write;

/* ── Estado del mediano plazo ─────────────────────────────────────── */

static int suspension_timeout_ms = 0;

/* Procesos en SUSP.READY, a la espera de que haya memoria para des-suspender. */
static t_list* cola_susp_ready = NULL;
static pthread_mutex_t mutex_susp_ready = PTHREAD_MUTEX_INITIALIZER;

/* Serializa las decisiones de transición sobre un Proceso bloqueado:
   BLOCK → SUSP.BLOCK (timer) vs. BLOCK/SUSP.BLOCK → READY/SUSP.READY (fin bloqueo). */
static pthread_mutex_t mutex_transicion_block = PTHREAD_MUTEX_INITIALIZER;

/* Se postea cuando hay memoria disponible para intentar des-suspender. */
static sem_t sem_dessuspender;

typedef struct {
    uint32_t pid;         // se busca por PID (los PID no se reutilizan) para evitar
    uint32_t episodio;    // usar un puntero a un PCB que pudo haberse liberado
} t_arg_timer;

/* ── Comunicación con Kernel Memory ───────────────────────────────── */

/* Pide a KM mover los segmentos del Proceso a SWAP. Requiere que el Proceso
   ya esté en SUSP.BLOCK. */
static void suspender_en_km(uint32_t pid) {
    pthread_mutex_lock(&mutex_km_write);

    t_paquete* pkt = crear_paquete(SUSPENDER_PROCESO);
    agregar_a_paquete(pkt, &pid, sizeof(uint32_t));
    enviar_paquete(pkt, fd_kernel_memory);
    eliminar_paquete(pkt);

    int cod = leer_operacion_km_skip_async();
    if (cod == SUSPENDER_PROCESO) {
        t_list* campos = recibir_paquete(fd_kernel_memory);
        int resultado = (campos && list_size(campos) >= 2) ? *(int*)list_get(campos, 1) : 0;
        if (campos) list_destroy_and_destroy_elements(campos, free);
        if (resultado != 1)
            log_error(logger, "SUSPENDER: KM no pudo suspender el PID %u", pid);
    } else {
        log_error(logger, "SUSPENDER: respuesta inesperada de KM: %d", cod);
        int tam = 0; void* buf = recibir_buffer(&tam, fd_kernel_memory); free(buf);
    }

    pthread_mutex_unlock(&mutex_km_write);
}

/* Pide a KM restaurar los segmentos del Proceso desde SWAP.
   Devuelve true si entró en memoria (KM usa búsqueda de huecos, sin compactar). */
static bool dessuspender_en_km(uint32_t pid) {
    pthread_mutex_lock(&mutex_km_write);

    t_paquete* pkt = crear_paquete(DESSUSPENDER_PROCESO);
    agregar_a_paquete(pkt, &pid, sizeof(uint32_t));
    enviar_paquete(pkt, fd_kernel_memory);
    eliminar_paquete(pkt);

    bool ok = false;
    int cod = leer_operacion_km_skip_async();
    if (cod == DESSUSPENDER_PROCESO) {
        t_list* campos = recibir_paquete(fd_kernel_memory);
        ok = (campos && list_size(campos) >= 2 && *(int*)list_get(campos, 1) == 1);
        if (campos) list_destroy_and_destroy_elements(campos, free);
    } else {
        log_error(logger, "DES-SUSPENDER: respuesta inesperada de KM: %d", cod);
        int tam = 0; void* buf = recibir_buffer(&tam, fd_kernel_memory); free(buf);
    }

    pthread_mutex_unlock(&mutex_km_write);
    return ok;
}

/* ── BLOCK → SUSP.BLOCK (timer de suspensión) ─────────────────────── */

static void* hilo_timer_suspension(void* arg) {
    t_arg_timer datos = *(t_arg_timer*)arg;
    free(arg);

    usleep((useconds_t)suspension_timeout_ms * 1000);

    pthread_mutex_lock(&mutex_transicion_block);
    /* Buscar el PCB por PID: si el Proceso finalizó, ya no existe → no hacer nada. */
    t_pcb* pcb = buscar_pcb_por_pid(datos.pid);
    bool suspender = (pcb != NULL &&
                      pcb->estado == BLOCK &&
                      pcb->episodio_block == datos.episodio);
    if (suspender) {
        pcb->tiempo_suspension = time(NULL);
        pcb_cambiar_estado(pcb, SUSP_BLOCK);   // loguea BLOCK → SUSP_BLOCK
        /* Volcar los segmentos a SWAP DENTRO del lock de transición. Es clave
           que el cambio de estado y el volcado a SWAP sean atómicos respecto de
           mediano_plazo_fin_bloqueo: si el fin de IO se intercalara entre ambos,
           podría mandar el Proceso a SUSP.READY y des-suspenderlo (restaurando
           su memoria) ANTES de que este hilo lo volcara a SWAP, dejándolo en
           READY con la memoria en SWAP → segfault "segmento no existe".
           Orden de locks: mutex_transicion_block → mutex_km_write (nunca al
           revés; ningún otro camino toma km_write y luego transicion). */
        suspender_en_km(datos.pid);
    }
    pthread_mutex_unlock(&mutex_transicion_block);
    return NULL;
}

void mediano_plazo_al_bloquear(t_pcb* pcb) {
    if (pcb == NULL || suspension_timeout_ms <= 0) return;

    t_arg_timer* arg = malloc(sizeof(t_arg_timer));
    arg->pid = pcb->pid;
    arg->episodio = pcb->episodio_block;   // el timer solo vale para este BLOCK

    pthread_t hilo;
    if (pthread_create(&hilo, NULL, hilo_timer_suspension, arg) != 0) {
        log_error(logger, "No se pudo crear el timer de suspensión para PID %u", pcb->pid);
        free(arg);
        return;
    }
    pthread_detach(hilo);
}

/* ── Fin de bloqueo: BLOCK→READY o SUSP.BLOCK→SUSP.READY ───────────── */

bool mediano_plazo_fin_bloqueo(t_pcb* pcb) {
    if (pcb == NULL) return false;

    pthread_mutex_lock(&mutex_transicion_block);
    if (pcb->estado == SUSP_BLOCK) {
        pcb_cambiar_estado(pcb, SUSP_READY);   // loguea SUSP_BLOCK → SUSP_READY
        pthread_mutex_unlock(&mutex_transicion_block);

        pthread_mutex_lock(&mutex_susp_ready);
        list_add(cola_susp_ready, pcb);
        pthread_mutex_unlock(&mutex_susp_ready);

        sem_post(&sem_dessuspender);   // intentar traerlo a memoria
        return true;
    }

    /* BLOCK normal: invalidar el timer pendiente y devolver a READY. */
    pcb->episodio_block++;
    pthread_mutex_unlock(&mutex_transicion_block);
    return false;
}

/* ── SUSP.READY → READY (des-suspensión) ──────────────────────────── */

/* Orden: prioridad más alta primero (menor número); a igual prioridad, el que
   lleva más tiempo suspendido (tiempo_suspension más antiguo). */
static bool comparar_prioridad_suspension(void* a, void* b) {
    t_pcb* pa = a;
    t_pcb* pb = b;
    if (pa->prioridad_actual != pb->prioridad_actual)
        return pa->prioridad_actual < pb->prioridad_actual;
    return pa->tiempo_suspension < pb->tiempo_suspension;
}

/* Un único hilo ejecuta esta función, de a una pasada por vez, por lo que
   cola_susp_ready sólo se modifica desde acá (remoción) o desde fin_bloqueo
   (agregado). Un candidato del snapshot sigue válido durante la pasada. */
static void intentar_dessuspension(void) {
    pthread_mutex_lock(&mutex_susp_ready);
    if (cola_susp_ready == NULL || list_is_empty(cola_susp_ready)) {
        pthread_mutex_unlock(&mutex_susp_ready);
        return;
    }
    t_list* candidatos = list_duplicate(cola_susp_ready);   // copia superficial
    pthread_mutex_unlock(&mutex_susp_ready);

    list_sort(candidatos, comparar_prioridad_suspension);

    for (int i = 0; i < list_size(candidatos); i++) {
        t_pcb* pcb = list_get(candidatos, i);

        if (dessuspender_en_km(pcb->pid)) {
            /* Entró en memoria: sacarlo de SUSP.READY y mandarlo a READY. */
            pthread_mutex_lock(&mutex_susp_ready);
            list_remove_element(cola_susp_ready, pcb);
            pthread_mutex_unlock(&mutex_susp_ready);

            encolar_ready(pcb);   // loguea SUSP_READY → READY y replanifica
        }
        /* Si no entró, se queda en SUSP.READY para el próximo intento. */
    }

    list_destroy(candidatos);
}

static void* hilo_dessuspension(void* _unused) {
    (void)_unused;
    while (1) {
        sem_wait(&sem_dessuspender);
        intentar_dessuspension();
    }
    return NULL;
}

void mediano_plazo_notificar_memoria_disponible(void) {
    sem_post(&sem_dessuspender);
}

void mediano_plazo_lock_estados(void) {
    pthread_mutex_lock(&mutex_transicion_block);
}

void mediano_plazo_unlock_estados(void) {
    pthread_mutex_unlock(&mutex_transicion_block);
}

t_list* mediano_plazo_extraer_suspendidos(void) {
    t_list* extraidos = list_create();

    pthread_mutex_lock(&mutex_susp_ready);
    if (cola_susp_ready != NULL) {
        while (!list_is_empty(cola_susp_ready)) {
            t_pcb* pcb = list_remove(cola_susp_ready, 0);
            if (pcb != NULL) {
                list_add(extraidos, pcb);
            }
        }
    }
    pthread_mutex_unlock(&mutex_susp_ready);

    return extraidos;
}

/* ── Inicialización ───────────────────────────────────────────────── */

void iniciar_planificacion_mediano_plazo(int timeout_ms) {
    suspension_timeout_ms = timeout_ms;
    cola_susp_ready = list_create();
    sem_init(&sem_dessuspender, 0, 0);

    pthread_t hilo;
    pthread_create(&hilo, NULL, hilo_dessuspension, NULL);
    pthread_detach(hilo);

    log_info(logger, "Planificador de mediano plazo iniciado (SUSPENSION_TIMEOUT=%d ms)", timeout_ms);
}
