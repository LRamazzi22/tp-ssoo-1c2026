#include <planificador_corto_plazo.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <semaphore.h>
#include <commons/collections/list.h>
#include <commons/log.h>
#include <utils/utils.h>
#include <utils/protocol.h>
#include <gestor_cpus.h>

extern t_log* logger;
extern t_list* cola_ready;
extern pthread_mutex_t mutex_ready;
extern sem_t sem_ready;
extern int quantum_global;
extern sem_t sem_cpu_libre;
extern bool desalojo_entre_colas;
extern int colas_cmn;
extern pthread_mutex_t mutex_planificacion;   // pausa la planificación durante la compactación
char algoritmo[6];

t_algoritmo_cola algoritmos_por_cola[MAX_COLAS_CMN];

void parsear_queues_algorithms(const char* raw) {
    if (raw == NULL) return;

    char* copia = strdup(raw);
    char* inicio = copia;
    if (*inicio == '[') inicio++;
    char* fin = inicio + strlen(inicio) - 1;
    if (*fin == ']') *fin = '\0';

    char** tokens = string_split(inicio, ",");
    for (int i = 0; tokens[i] != NULL && i < MAX_COLAS_CMN; i++) {
        if (strstr(tokens[i], "RR") != NULL)
            algoritmos_por_cola[i] = ALG_RR;
        else
            algoritmos_por_cola[i] = ALG_FIFO;
    }

    for (int i = 0; tokens[i] != NULL; i++) free(tokens[i]);
    free(tokens);
    free(copia);
}

void iniciar_planificacion_corto_plazo(char* algoritmo_elegido) {
    strcpy(algoritmo, algoritmo_elegido);
    pthread_t hilo_pcp;
    pthread_create(&hilo_pcp, NULL, hilo_planificador_corto_plazo, NULL);
    pthread_detach(hilo_pcp);
}

/* ── Quantum (RR) ─────────────────────────────────────────────────── */
/* El cronómetro resuelve la CPU por PID al vencer: si el Proceso ya no
   está ejecutando (terminó, se bloqueó o fue desalojado antes), no
   interrumpe a nadie. Así evitamos interrumpir a otra CPU/Proceso que
   haya reutilizado ese socket. */
void* hilo_cronometro_quantum(void* args) {
    uint32_t pid = *(uint32_t*) args;
    free(args);

    usleep(quantum_global * 1000);

    t_cpu* cpu = gestor_cpus_buscar_por_pid(pid);
    if (cpu != NULL) {
        t_paquete* paquete_interrupcion = crear_paquete(INTERRUPCION_QUANTUM);
        agregar_int_a_paquete(paquete_interrupcion, (int)pid);
        enviar_paquete(paquete_interrupcion, cpu->socket);
        eliminar_paquete(paquete_interrupcion);
        log_info(logger, "Interrupción de fin de quantum enviada al PID %u", pid);
    }
    return NULL;
}

static void lanzar_quantum(uint32_t pid) {
    uint32_t* arg = malloc(sizeof(uint32_t));
    *arg = pid;

    pthread_t hilo_quantum;
    pthread_create(&hilo_quantum, NULL, hilo_cronometro_quantum, arg);
    pthread_detach(hilo_quantum);
}

/* ── Selección de Proceso según algoritmo ─────────────────────────── */
/* CMN: recorre las colas de prioridad 0 (más prioritaria) a N-1 y saca el
   primer Proceso de la primera cola no vacía (FIFO/RR dentro de la cola).
   Los Procesos con una prioridad fuera del rango configurado NO se planifican:
   la consigna define una cola por nivel de prioridad y aclara que "no se
   deberán planificar Procesos que tengan un nivel de prioridad fuera del rango
   definido dentro del archivo de configuración". */
t_pcb* algoritmo_colas_multinivel() {
    if (list_is_empty(cola_ready)) return NULL;

    for (uint32_t prio = 0; prio < (uint32_t)colas_cmn; prio++) {
        for (int i = 0; i < list_size(cola_ready); i++) {
            t_pcb* cand = list_get(cola_ready, i);
            if (cand != NULL && cand->prioridad_actual == prio) {
                return list_remove(cola_ready, i);
            }
        }
    }

    for (int i = 0; i < list_size(cola_ready); i++) {
        t_pcb* cand = list_get(cola_ready, i);
        if (cand != NULL)
            log_warning(logger, "## (%u) No se planifica: prioridad %u fuera del rango de colas (0..%d)",
                        cand->pid, cand->prioridad_actual, colas_cmn - 1);
    }
    return NULL;
}

t_pcb* algoritmo_fifo() {
    if (list_is_empty(cola_ready)) {
        return NULL;
    }
    return list_remove(cola_ready, 0);
}

/* RR usa la misma selección que FIFO; el quantum se lanza en el despacho,
   una vez que sabemos a qué CPU va el Proceso. */
t_pcb* algoritmo_round_robin() {
    return algoritmo_fifo();
}

/* ¿El Proceso elegido corre con quantum? RR siempre; CMN sólo si la cola de
   su prioridad está configurada como RR. */
static bool proceso_usa_quantum(t_pcb* pcb) {
    if (strcmp(algoritmo, "RR") == 0) return true;
    if (strcmp(algoritmo, "CMN") == 0) {
        uint32_t prio = pcb->prioridad_actual;
        if (prio < (uint32_t)colas_cmn && algoritmos_por_cola[prio] == ALG_RR)
            return true;
    }
    return false;
}

/* ── Desalojo por cola más prioritaria (CMN) ──────────────────────── */
/* Lo llaman tanto encolar_ready (largo plazo) como la herencia de
   prioridades (mutex). Si hay una CPU libre no desaloja: el Proceso recién
   llegado se despachará en la CPU libre. Si están todas ocupadas, desaloja
   a la que corre el Proceso menos prioritario, siempre que sea menos
   prioritario que el recién llegado. */
void evaluar_desalojo_por_prioridad(t_pcb* recien_llegado) {
    if (recien_llegado == NULL) return;
    if (strcmp(algoritmo, "CMN") != 0 || !desalojo_entre_colas) return;
    if (gestor_cpus_hay_libre()) return;

    t_cpu* victima = gestor_cpus_menos_prioritaria();
    if (victima != NULL && victima->pcb_ejecutando != NULL &&
        recien_llegado->prioridad_actual < victima->pcb_ejecutando->prioridad_actual) {

        t_paquete* interrupcion = crear_paquete(INTERRUPCION_REQUEST);
        agregar_int_a_paquete(interrupcion, (int)victima->pcb_ejecutando->pid);
        enviar_paquete(interrupcion, victima->socket);
        eliminar_paquete(interrupcion);

        log_info(logger, "## (%u) Prioridad: %u - Desalojado por cola más prioritaria por el proceso %u con prioridad %u",
            victima->pcb_ejecutando->pid, victima->pcb_ejecutando->prioridad_actual,
            recien_llegado->pid, recien_llegado->prioridad_actual);
    }
}

void notificar_cambio_prioridad(t_pcb* pcb) {
    if (pcb == NULL || pcb->estado != READY) return;
    evaluar_desalojo_por_prioridad(pcb);
}

/* Retorno de syscall a la misma CPU */
bool despachar_en_cpu(t_cpu* cpu, t_pcb* pcb) {
    if (cpu == NULL || pcb == NULL) return false;

    /* Si hay una compactación en curso no se despacha nada hasta que termine. */
    pthread_mutex_lock(&mutex_planificacion);

    if (!gestor_cpus_reasignar(cpu, pcb)) {
        pthread_mutex_unlock(&mutex_planificacion);
        return false;
    }

    t_paquete* paquete_cpu = crear_paquete(EJECUTAR_PROCESO);
    agregar_int_a_paquete(paquete_cpu, (int)pcb->pid);
    enviar_paquete(paquete_cpu, cpu->socket);
    eliminar_paquete(paquete_cpu);

    log_info(logger, "## (%u) Finalizó la syscall y vuelve a ejecutar en la CPU %s",
             pcb->pid, cpu->id);

    if (proceso_usa_quantum(pcb)) {
        lanzar_quantum(pcb->pid);
    }

    pthread_mutex_unlock(&mutex_planificacion);
    return true;
}

/* ── Hilo planificador de corto plazo ─────────────────────────────── */
void* hilo_planificador_corto_plazo(void* _unused) {
    (void)_unused;
    while (1) {
        sem_wait(&sem_cpu_libre);   // esperar a que haya al menos una CPU libre
        sem_wait(&sem_ready);       // esperar a que haya al menos un Proceso READY

        /* Respetar la pausa de planificación durante una compactación. */
        pthread_mutex_lock(&mutex_planificacion);

        pthread_mutex_lock(&mutex_ready);
        t_pcb* pcb = NULL;
        if (strcmp(algoritmo, "FIFO") == 0) {
            pcb = algoritmo_fifo();
        } else if (strcmp(algoritmo, "RR") == 0) {
            pcb = algoritmo_round_robin();
        } else if (strcmp(algoritmo, "CMN") == 0) {
            pcb = algoritmo_colas_multinivel();
        } else {
            log_error(logger, "Algoritmo de planificacion no reconocido: %s", algoritmo);
        }
        pthread_mutex_unlock(&mutex_ready);

        if (pcb == NULL) {
            pthread_mutex_unlock(&mutex_planificacion);
            sem_post(&sem_cpu_libre);   // devolvemos el turno de CPU que consumimos
            continue;
        }

        t_cpu* cpu = gestor_cpus_asignar(pcb);
        if (cpu == NULL) {
            /* No debería ocurrir: teníamos turno de CPU. Puede pasar si una
               CPU libre se desconectó en la ventana. Revertimos el Proceso. */
            pthread_mutex_lock(&mutex_ready);
            list_add_in_index(cola_ready, 0, pcb);
            pthread_mutex_unlock(&mutex_ready);
            pthread_mutex_unlock(&mutex_planificacion);
            sem_post(&sem_ready);
            usleep(10000);
            continue;
        }

        pcb->estado = EXEC;
        log_info(logger, "## (%u) Pasa del estado READY al estado EXEC", pcb->pid);

        t_paquete* paquete_cpu = crear_paquete(EJECUTAR_PROCESO);
        agregar_int_a_paquete(paquete_cpu, (int)pcb->pid);
        enviar_paquete(paquete_cpu, cpu->socket);
        eliminar_paquete(paquete_cpu);

        if (proceso_usa_quantum(pcb)) {
            lanzar_quantum(pcb->pid);
        }

        pthread_mutex_unlock(&mutex_planificacion);
    }
    return NULL;
}
