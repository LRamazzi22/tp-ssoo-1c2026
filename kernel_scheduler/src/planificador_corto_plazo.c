#include <planificador_corto_plazo.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <commons/collections/list.h>
#include <commons/log.h>
#include <utils/utils.h>

extern t_log* logger;
<<<<<<< HEAD

typedef enum {
    PLAN_FIFO,
    PLAN_RR,
    PLAN_MULTINIVEL
} t_algoritmo_planificacion;

typedef enum {
    COLA_FIFO,
    COLA_RR
} t_algoritmo_cola;

typedef struct {
    t_pcb* pcb;
    uint32_t prioridad;
    uint32_t quantum_restante;
} t_proceso_corto;

typedef struct {
    char* nombre;
    bool tomado;
    uint32_t dueño_pid;
    t_list* cola_espera; // lista de uint32_t* pids esperando el mutex
} t_mutex_planificador;

static t_algoritmo_planificacion algoritmo_global = PLAN_FIFO;
static t_algoritmo_cola algoritmo_por_cola = COLA_FIFO;
static bool desalojo_entre_colas = true;
static uint32_t cantidad_colas = 4;
static uint32_t quantum_default = 4;

static t_list* cola_ready_simple = NULL;
static t_list* colas_multinivel = NULL;
static t_list* mutexes = NULL;
static t_proceso_corto* proceso_ejecutando = NULL;

static t_proceso_corto* proceso_crear(t_pcb* pcb, uint32_t prioridad){
    if (!pcb) return NULL;
    t_proceso_corto* proceso = malloc(sizeof(t_proceso_corto));
    if (!proceso) return NULL;

    proceso->pcb = pcb;
    proceso->prioridad = prioridad;
    proceso->quantum_restante = quantum_default;
    return proceso;
=======
extern t_list* cola_ready;
extern pthread_mutex_t mutex_ready;
extern pthread_cond_t cond_ready;
extern int cpu_socket_global; // Se usa para verificar si la cpu esta conectada

void iniciar_planificacion_corto_plazo(){
    pthread_t hilo_pcp;
    pthread_create(&hilo_pcp, NULL, hilo_planificador_corto_plazo, NULL);
    pthread_detach(hilo_pcp);
>>>>>>> checkpoint_2
}

static void proceso_destruir(t_proceso_corto* proceso){
    if (!proceso) return;
    free(proceso);
}

static bool prioridad_valida(uint32_t prioridad){
    return prioridad < cantidad_colas;
}

static t_mutex_planificador* buscar_mutex(const char* nombre){
    for (int i = 0; i < list_size(mutexes); i++){
        t_mutex_planificador* mutex = list_get(mutexes, i);
        if (strcmp(mutex->nombre, nombre) == 0) return mutex;
    }
    return NULL;
}

<<<<<<< HEAD
static t_mutex_planificador* crear_mutex(const char* nombre){
    t_mutex_planificador* mutex = malloc(sizeof(t_mutex_planificador));
    if (!mutex) return NULL;
    mutex->nombre = strdup(nombre);
    mutex->tomado = false;
    mutex->dueño_pid = 0;
    mutex->cola_espera = list_create();
    list_add(mutexes, mutex);
    return mutex;
}

static void cambiar_prioridad_proceso_interno(t_proceso_corto* proceso, uint32_t nueva_prioridad){
    if (!proceso || proceso->prioridad == nueva_prioridad) return;
    uint32_t anterior = proceso->prioridad;
    proceso->prioridad = nueva_prioridad;
    log_info(logger, "## %u Cambio de prioridad: %u - %u", proceso->pcb->pid, anterior, nueva_prioridad);
}

static void encolar_proceso(t_proceso_corto* proceso){
    if (!proceso) return;
    if (algoritmo_global == PLAN_MULTINIVEL){
        if (!prioridad_valida(proceso->prioridad)){
            log_warning(logger, "Proceso pid=%u prioridad %u fuera de rango, no se planifica", proceso->pcb->pid, proceso->prioridad);
            proceso_destruir(proceso);
            return;
        }
        t_list* cola = list_get(colas_multinivel, proceso->prioridad);
        list_add(cola, proceso);
        return;
    }
    list_add(cola_ready_simple, proceso);
}

static t_proceso_corto* desencolar_siguiente(void){
    if (algoritmo_global == PLAN_MULTINIVEL){
        for (uint32_t i = 0; i < cantidad_colas; i++){
            t_list* cola = list_get(colas_multinivel, i);
            if (!list_is_empty(cola)){
                return list_remove(cola, 0);
            }
        }
        return NULL;
    }

    if (list_is_empty(cola_ready_simple)) return NULL;
    return list_remove(cola_ready_simple, 0);
}

static void colocar_proceso_de_vuelta(t_proceso_corto* proceso){
    if (!proceso) return;
    if (algoritmo_global == PLAN_MULTINIVEL){
        t_list* cola = list_get(colas_multinivel, proceso->prioridad);
        list_add(cola, proceso);
    } else {
        list_add(cola_ready_simple, proceso);
    }
}

static void desalojar_actual_por_proceso_nuevo(t_proceso_corto* nuevo){
    if (!proceso_ejecutando || !nuevo) return;
    if (!desalojo_entre_colas){
        encolar_proceso(nuevo);
        return;
    }

    if (nuevo->prioridad < proceso_ejecutando->prioridad){
        log_info(logger,
            "## (%u) Prioridad: %u - Desalojado por cola más prioritaria por el proceso %u con prioridad %u",
            proceso_ejecutando->pcb->pid,
            proceso_ejecutando->prioridad,
            nuevo->pcb->pid,
            nuevo->prioridad);
        colocar_proceso_de_vuelta(proceso_ejecutando);
        proceso_ejecutando = nuevo;
        return;
    }

    encolar_proceso(nuevo);
}

void iniciar_planificacion_corto_plazo(void){
    cola_ready_simple = list_create();
    colas_multinivel = list_create();
    mutexes = list_create();
    proceso_ejecutando = NULL;

    for (uint32_t i = 0; i < cantidad_colas; i++){
        list_add(colas_multinivel, list_create());
    }
}

void planificador_agregar_proceso_ready(t_pcb* pcb, uint32_t prioridad){
    if (!pcb) return;
    t_proceso_corto* proceso = proceso_crear(pcb, prioridad);
    if (!proceso) return;

    if (algoritmo_global == PLAN_MULTINIVEL && proceso_ejecutando){
        desalojar_actual_por_proceso_nuevo(proceso);
        return;
    }

    encolar_proceso(proceso);
}

void algoritmo_fifo(void){
    if (proceso_ejecutando) return;
    proceso_ejecutando = desencolar_siguiente();
}

void algoritmo_round_robin(void){
    if (!proceso_ejecutando){
        proceso_ejecutando = desencolar_siguiente();
        return;
    }

    if (!list_is_empty(cola_ready_simple)){
        log_info(logger, "## (%u) - Desalojado por fin de quantum", proceso_ejecutando->pcb->pid);
        colocar_proceso_de_vuelta(proceso_ejecutando);
        proceso_ejecutando = desencolar_siguiente();
    }
}

void algoritmo_colas_multinivel(void){
    if (!proceso_ejecutando){
        proceso_ejecutando = desencolar_siguiente();
        return;
    }

    if (algoritmo_por_cola == COLA_RR){
        t_list* cola = list_get(colas_multinivel, proceso_ejecutando->prioridad);
        if (!list_is_empty(cola)){
            log_info(logger, "## (%u) - Desalojado por fin de quantum", proceso_ejecutando->pcb->pid);
            colocar_proceso_de_vuelta(proceso_ejecutando);
            proceso_ejecutando = desencolar_siguiente();
        }
    }
}

void planificador_mutex_tomar(uint32_t pid, const char* nombre_mutex){
    if (!nombre_mutex) return;
    t_mutex_planificador* mutex = buscar_mutex(nombre_mutex);
    if (!mutex) mutex = crear_mutex(nombre_mutex);

    if (!mutex->tomado){
        mutex->tomado = true;
        mutex->dueño_pid = pid;
        log_info(logger, "## (%u) Toma el Mutex %s", pid, nombre_mutex);
        return;
    }

    uint32_t* pid_espera = malloc(sizeof(uint32_t));
    *pid_espera = pid;
    list_add(mutex->cola_espera, pid_espera);
}

void planificador_mutex_liberar(uint32_t pid, const char* nombre_mutex){
    if (!nombre_mutex) return;
    t_mutex_planificador* mutex = buscar_mutex(nombre_mutex);
    if (!mutex || !mutex->tomado || mutex->dueño_pid != pid) return;

    log_info(logger, "## (%u) Libera el Mutex %s", pid, nombre_mutex);
    if (list_is_empty(mutex->cola_espera)){
        mutex->tomado = false;
        mutex->dueño_pid = 0;
        return;
    }

    uint32_t* siguiente_pid = list_remove(mutex->cola_espera, 0);
    mutex->dueño_pid = *siguiente_pid;
    free(siguiente_pid);
    log_info(logger, "## (%u) Toma el Mutex %s", mutex->dueño_pid, nombre_mutex);
}

void planificador_cambiar_prioridad(uint32_t pid, uint32_t nueva_prioridad){
    if (!prioridad_valida(nueva_prioridad)) return;

    for (int i = 0; i < list_size(colas_multinivel); i++){
        t_list* cola = list_get(colas_multinivel, i);
        for (int j = 0; j < list_size(cola); j++){
            t_proceso_corto* proceso = list_get(cola, j);
            if (proceso->pcb->pid == pid){
                cambiar_prioridad_proceso_interno(proceso, nueva_prioridad);
                t_proceso_corto* extraido = list_remove(cola, j);
                encolar_proceso(extraido);
                return;
            }
        }
    }

    if (proceso_ejecutando && proceso_ejecutando->pcb->pid == pid){
        cambiar_prioridad_proceso_interno(proceso_ejecutando, nueva_prioridad);
    }
}
=======
}

void* hilo_planificador_corto_plazo(void* _unused) {
    while(1) {
        pthread_mutex_lock(&mutex_ready);
        
        while(list_is_empty(cola_ready)) {
            pthread_cond_wait(&cond_ready, &mutex_ready);
        }

        // --- ALGORITMO FIFO ---
        // Sacamos siempre el elemento 0 (el primero que entró)
        t_pcb* pcb_a_ejecutar = list_remove(cola_ready, 0);
        pthread_mutex_unlock(&mutex_ready);

        while(cpu_socket_global == -1) {
            usleep(50000); // Esperamos 50ms para no quemar el procesador
        }

        // Cambio de estado
        pcb_a_ejecutar->psw = EXEC;
        
        // Log OBLIGATORIO del TP
        log_info(logger, "## (%u) Pasa del estado READY al estado EXEC", pcb_a_ejecutar->pid);

        // Le mandamos el PID a la CPU para que arranque a ejecutar
        t_paquete* paquete_cpu = crear_paquete(EJECUTAR_PROCESO);
        agregar_int_a_paquete(paquete_cpu, pcb_a_ejecutar->pid);
        
        enviar_paquete(paquete_cpu, cpu_socket_global);
        eliminar_paquete(paquete_cpu);
        
        // NOTA: Acá el hilo de corto plazo frena. No puede mandar otro proceso 
        // hasta que la CPU le devuelva el actual.
        // La lógica de recepción la vamos a manejar en el atender_cliente del main.
    }
    return NULL;
}
>>>>>>> checkpoint_2
