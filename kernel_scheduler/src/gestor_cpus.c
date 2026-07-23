#include <gestor_cpus.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <semaphore.h>
#include <commons/collections/list.h>
#include <commons/log.h>
#include <utils/utils.h>
#include <utils/protocol.h>

extern t_log* logger;
extern sem_t  sem_cpu_libre;   // definido en main.c: cantidad de CPUs libres

static t_list*         cpus         = NULL;
static pthread_mutex_t mutex_cpus   = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  cond_liberada = PTHREAD_COND_INITIALIZER; // señala "una CPU se liberó/desconectó"

void gestor_cpus_inicializar(void) {
    pthread_mutex_lock(&mutex_cpus);
    if (cpus == NULL) cpus = list_create();
    pthread_mutex_unlock(&mutex_cpus);
}

t_cpu* gestor_cpus_registrar(int socket, const char* id) {
    t_cpu* cpu = malloc(sizeof(t_cpu));
    cpu->socket = socket;
    strncpy(cpu->id, id ? id : "", sizeof(cpu->id) - 1);
    cpu->id[sizeof(cpu->id) - 1] = '\0';
    cpu->libre = true;
    cpu->pcb_ejecutando = NULL;
    cpu->proceso_devuelto = false;

    pthread_mutex_lock(&mutex_cpus);
    if (cpus == NULL) cpus = list_create();
    list_add(cpus, cpu);
    pthread_mutex_unlock(&mutex_cpus);

    sem_post(&sem_cpu_libre);   // hay una CPU más disponible para planificar
    return cpu;
}

static t_cpu* buscar_por_socket_sin_lock(int socket) {
    for (int i = 0; i < list_size(cpus); i++) {
        t_cpu* c = list_get(cpus, i);
        if (c->socket == socket) return c;
    }
    return NULL;
}

t_pcb* gestor_cpus_eliminar(int socket) {
    pthread_mutex_lock(&mutex_cpus);
    t_pcb* pcb = NULL;
    for (int i = 0; i < list_size(cpus); i++) {
        t_cpu* c = list_get(cpus, i);
        if (c->socket == socket) {
            pcb = c->pcb_ejecutando;
            bool estaba_libre = c->libre;
            list_remove(cpus, i);
            free(c);
            /* Si la CPU estaba libre había un turno pendiente en el semáforo
               que ya no corresponde a ninguna CPU: lo consumimos. */
            if (estaba_libre) sem_trywait(&sem_cpu_libre);
            break;
        }
    }
    pthread_cond_broadcast(&cond_liberada);
    pthread_mutex_unlock(&mutex_cpus);
    return pcb;
}

t_cpu* gestor_cpus_buscar_por_socket(int socket) {
    pthread_mutex_lock(&mutex_cpus);
    t_cpu* c = buscar_por_socket_sin_lock(socket);
    pthread_mutex_unlock(&mutex_cpus);
    return c;
}

t_cpu* gestor_cpus_buscar_por_pid(uint32_t pid) {
    pthread_mutex_lock(&mutex_cpus);
    t_cpu* found = NULL;
    for (int i = 0; i < list_size(cpus); i++) {
        t_cpu* c = list_get(cpus, i);
        if (!c->libre && c->pcb_ejecutando && c->pcb_ejecutando->pid == pid) {
            found = c;
            break;
        }
    }
    pthread_mutex_unlock(&mutex_cpus);
    return found;
}

t_cpu* gestor_cpus_asignar(t_pcb* pcb) {
    pthread_mutex_lock(&mutex_cpus);
    t_cpu* elegida = NULL;
    for (int i = 0; i < list_size(cpus); i++) {
        t_cpu* c = list_get(cpus, i);
        if (c->libre) { elegida = c; break; }
    }
    if (elegida) {
        elegida->libre = false;
        elegida->pcb_ejecutando = pcb;
        elegida->proceso_devuelto = false;
    }
    pthread_mutex_unlock(&mutex_cpus);
    return elegida;
}

void gestor_cpus_marcar_devuelto(t_cpu* cpu) {
    if (!cpu) return;
    pthread_mutex_lock(&mutex_cpus);
    if (buscar_por_socket_sin_lock(cpu->socket) == cpu) {
        cpu->proceso_devuelto = true;
        /* La CPU dejó de ejecutar: una compactación que esté esperando el
           desalojo de todas las CPUs ya puede darla por desalojada. */
        pthread_cond_broadcast(&cond_liberada);
    }
    pthread_mutex_unlock(&mutex_cpus);
}

bool gestor_cpus_reasignar(t_cpu* cpu, t_pcb* pcb) {
    if (!cpu || !pcb) return false;
    pthread_mutex_lock(&mutex_cpus);
    bool ok = (buscar_por_socket_sin_lock(cpu->socket) == cpu);
    if (ok) {
        cpu->libre = false;
        cpu->pcb_ejecutando = pcb;
        cpu->proceso_devuelto = false;
    }
    pthread_mutex_unlock(&mutex_cpus);
    return ok;
}

void gestor_cpus_liberar(t_cpu* cpu) {
    if (!cpu) return;
    pthread_mutex_lock(&mutex_cpus);
    cpu->libre = true;
    cpu->pcb_ejecutando = NULL;
    cpu->proceso_devuelto = false;
    pthread_cond_broadcast(&cond_liberada);
    pthread_mutex_unlock(&mutex_cpus);
    sem_post(&sem_cpu_libre);
}

bool gestor_cpus_hay_libre(void) {
    pthread_mutex_lock(&mutex_cpus);
    bool hay = false;
    for (int i = 0; i < list_size(cpus); i++) {
        t_cpu* c = list_get(cpus, i);
        if (c->libre) { hay = true; break; }
    }
    pthread_mutex_unlock(&mutex_cpus);
    return hay;
}

t_cpu* gestor_cpus_menos_prioritaria(void) {
    pthread_mutex_lock(&mutex_cpus);
    t_cpu* peor = NULL;
    for (int i = 0; i < list_size(cpus); i++) {
        t_cpu* c = list_get(cpus, i);
        /* Sólo son candidatas a desalojo las que realmente están ejecutando:
           una CPU que ya devolvió su Proceso no tiene nada que desalojar. */
        if (!c->libre && !c->proceso_devuelto && c->pcb_ejecutando) {
            if (peor == NULL ||
                c->pcb_ejecutando->prioridad_actual > peor->pcb_ejecutando->prioridad_actual) {
                peor = c;
            }
        }
    }
    pthread_mutex_unlock(&mutex_cpus);
    return peor;
}

int gestor_cpus_desalojar_todas(int socket_excluido) {
    pthread_mutex_lock(&mutex_cpus);
    int enviadas = 0;
    for (int i = 0; i < list_size(cpus); i++) {
        t_cpu* c = list_get(cpus, i);
        if (!c->libre && !c->proceso_devuelto &&
            c->socket != socket_excluido && c->pcb_ejecutando) {
            t_paquete* pkt = crear_paquete(INTERRUPCION_REQUEST);
            agregar_int_a_paquete(pkt, (int)c->pcb_ejecutando->pid);
            enviar_paquete(pkt, c->socket);
            eliminar_paquete(pkt);
            enviadas++;
        }
    }
    pthread_mutex_unlock(&mutex_cpus);
    return enviadas;
}

void gestor_cpus_esperar_todas_libres(int socket_excluido) {
    pthread_mutex_lock(&mutex_cpus);
    bool hay_ejecutando = true;
    while (hay_ejecutando) {
        hay_ejecutando = false;
        for (int i = 0; i < list_size(cpus); i++) {
            t_cpu* c = list_get(cpus, i);
            if (!c->libre && !c->proceso_devuelto && c->socket != socket_excluido) {
                hay_ejecutando = true;
                break;
            }
        }
        if (hay_ejecutando)
            pthread_cond_wait(&cond_liberada, &mutex_cpus);
    }
    pthread_mutex_unlock(&mutex_cpus);
}
