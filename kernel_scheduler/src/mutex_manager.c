#include <mutex_manager.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <commons/log.h>
#include <commons/collections/list.h>
#include <commons/collections/queue.h>
#include <utils/utils.h>
#include <gestor_procesos.h>

extern t_log* logger;
extern t_list* cola_ready;
extern pthread_mutex_t mutex_ready;
extern pthread_cond_t cond_ready;

typedef struct {
    char* nombre;
    bool tomado;
    uint32_t pid_dueno;
    t_queue* procesos_esperando;
} t_mutex;

static t_list* lista_mutex = NULL;
static pthread_mutex_t mutex_lista = PTHREAD_MUTEX_INITIALIZER;

void mutex_manager_inicializar(void) {
    pthread_mutex_lock(&mutex_lista);
    if (lista_mutex == NULL) {
        lista_mutex = list_create();
    }
    pthread_mutex_unlock(&mutex_lista);
}

static t_mutex* buscar_mutex(const char* nombre) {
    if (lista_mutex == NULL) return NULL;
    for (int i = 0; i < list_size(lista_mutex); i++) {
        t_mutex* m = list_get(lista_mutex, i);
        if (strcmp(m->nombre, nombre) == 0) {
            return m;
        }
    }
    return NULL;
}

void mutex_manager_crear(uint32_t pid, const char* nombre) {
    pthread_mutex_lock(&mutex_lista);

    if (buscar_mutex(nombre) != NULL) {
        log_warning(logger, "El mutex %s ya existía, ignoro el create del PID %u", nombre, pid);
        pthread_mutex_unlock(&mutex_lista);
        return;
    }

    t_mutex* nuevo = malloc(sizeof(t_mutex));
    nuevo->nombre = strdup(nombre);
    nuevo->tomado = false;
    nuevo->pid_dueno = 0;
    nuevo->procesos_esperando = queue_create();

    list_add(lista_mutex, nuevo);
    pthread_mutex_unlock(&mutex_lista);

    log_info(logger, "## (%u) creó el Mutex %s", pid, nombre);
}

bool mutex_manager_lock(t_pcb* pcb, const char* nombre) {
    pthread_mutex_lock(&mutex_lista);

    t_mutex* m = buscar_mutex(nombre);
    if (m == NULL) {
        // No fue creado antes, el comportamiento queda a definir. Por ahora lo dejamos pasar.
        pthread_mutex_unlock(&mutex_lista);
        log_warning(logger, "PID %u quiso tomar el mutex %s sin haberlo creado", pcb->pid, nombre);
        return true;
    }

    if (!m->tomado) {
        m->tomado = true;
        m->pid_dueno = pcb->pid;
        list_add(pcb->mutexes_tomados, strdup(nombre));
        pthread_mutex_unlock(&mutex_lista);
        log_info(logger, "## (%u) Toma el Mutex %s", pcb->pid, nombre);
        return true;
    }

    // Estaba tomado, dejamos al proceso esperando en la cola del mutex
    queue_push(m->procesos_esperando, pcb);
    pthread_mutex_unlock(&mutex_lista);
    log_info(logger, "## (%u) bloqueado esperando Mutex %s", pcb->pid, nombre);
    return false;
}

bool mutex_manager_unlock(uint32_t pid, const char* nombre) {
    pthread_mutex_lock(&mutex_lista);

    t_mutex* m = buscar_mutex(nombre);
    if (m == NULL) {
        pthread_mutex_unlock(&mutex_lista);
        log_warning(logger, "PID %u intentó liberar el mutex %s y no existe", pid, nombre);
        return false;
    }

    if (!m->tomado || m->pid_dueno != pid) {
        pthread_mutex_unlock(&mutex_lista);
        log_warning(logger, "PID %u quiso liberar el mutex %s que no tenía", pid, nombre);
        return false;
    }

    // Lo sacamos de la lista del dueño anterior
    t_pcb* pcb_dueno = buscar_pcb_por_pid(pid);
    if (pcb_dueno != NULL && pcb_dueno->mutexes_tomados != NULL) {
        for (int i = 0; i < list_size(pcb_dueno->mutexes_tomados); i++) {
            char* nombre_guardado = list_get(pcb_dueno->mutexes_tomados, i);
            if (strcmp(nombre_guardado, nombre) == 0) {
                list_remove_and_destroy_element(pcb_dueno->mutexes_tomados, i, free);
                break;
            }
        }
    }

    log_info(logger, "## (%u) Libera el Mutex %s", pid, nombre);

    // Si había alguien esperando, se lo damos y lo mandamos a READY
    if (!queue_is_empty(m->procesos_esperando)) {
        t_pcb* siguiente = queue_pop(m->procesos_esperando);
        m->pid_dueno = siguiente->pid;
        list_add(siguiente->mutexes_tomados, strdup(nombre));
        log_info(logger, "## (%u) Toma el Mutex %s", siguiente->pid, nombre);

        pcb_cambiar_estado(siguiente, READY);
        pthread_mutex_lock(&mutex_ready);
        list_add(cola_ready, siguiente);
        pthread_mutex_unlock(&mutex_ready);
        pthread_cond_broadcast(&cond_ready);
    } else {
        m->tomado = false;
        m->pid_dueno = 0;
    }

    pthread_mutex_unlock(&mutex_lista);
    return true;
}

void mutex_manager_quitar_de_colas_de_espera(t_pcb* pcb) {
    if (pcb == NULL) return;

    pthread_mutex_lock(&mutex_lista);
    if (lista_mutex == NULL) {
        pthread_mutex_unlock(&mutex_lista);
        return;
    }

    // Vaciamos cada cola en una temporal y reencolamos sin el pcb objetivo
    for (int i = 0; i < list_size(lista_mutex); i++) {
        t_mutex* m = list_get(lista_mutex, i);
        if (m->procesos_esperando == NULL) continue;

        t_queue* nueva = queue_create();
        while (!queue_is_empty(m->procesos_esperando)) {
            t_pcb* candidato = queue_pop(m->procesos_esperando);
            if (candidato != pcb) {
                queue_push(nueva, candidato);
            }
        }
        queue_destroy(m->procesos_esperando);
        m->procesos_esperando = nueva;
    }
    pthread_mutex_unlock(&mutex_lista);
}

void mutex_manager_liberar_de_proceso(t_pcb* pcb) {
    if (pcb == NULL) return;

    // Buscamos qué mutex tiene tomados este pid y los liberamos uno por uno
    pthread_mutex_lock(&mutex_lista);
    if (lista_mutex == NULL) {
        pthread_mutex_unlock(&mutex_lista);
        return;
    }

    t_list* a_liberar = list_create();
    for (int i = 0; i < list_size(lista_mutex); i++) {
        t_mutex* m = list_get(lista_mutex, i);
        if (m->tomado && m->pid_dueno == pcb->pid) {
            list_add(a_liberar, strdup(m->nombre));
        }
    }
    pthread_mutex_unlock(&mutex_lista);

    // Limpiamos la lista del pcb antes para que el unlock no intente volver a sacarlos
    if (pcb->mutexes_tomados != NULL) {
        list_clean_and_destroy_elements(pcb->mutexes_tomados, free);
    }

    while (!list_is_empty(a_liberar)) {
        char* nombre = list_remove(a_liberar, 0);
        mutex_manager_unlock(pcb->pid, nombre);
        free(nombre);
    }
    list_destroy(a_liberar);
}
