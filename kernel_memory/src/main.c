#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <poll.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <utils/utils.h>
#include <commons/collections/list.h>
#include <errno.h>

t_log* logger;
t_config* config_global;

/* ── Estructuras de datos ─────────────────────────────────────────── */

typedef struct {
    uint32_t base;
    uint32_t tamanio;
} t_hueco;

typedef struct {
    int fd;
    uint32_t tamanio;
    uint32_t base_global;
    char ip[46];        /* IP donde el Memory Stick escucha CPUs */
    char puerto[16];    /* Puerto donde el Memory Stick escucha CPUs */
    pthread_mutex_t mutex_io;
} t_memory_stick_info;

/* Segmento almacenado en SWAP mientras el Proceso está suspendido.
   'bloques' es una lista ordenada de uint32_t* con los números de bloque
   de SWAP que contienen el segmento (los bloques se asignan por segmento). */
typedef struct {
    uint32_t id;
    uint32_t limite;
    t_list*  bloques;           /* uint32_t* */
} t_segmento_swap;

typedef struct {
    uint32_t pid;
    char** instrucciones;
    int num_instrucciones;
    t_registros_cpu contexto;
    t_list* tabla_segmentos;    /* t_segmento* */
    bool suspendido;
    t_list* segmentos_en_swap;  /* t_segmento_swap* */
} t_proceso;

/* ── Globales ────────────────────────────────────────────────────── */

t_list* lista_procesos  = NULL;
t_list* lista_sticks    = NULL;   /* t_memory_stick_info* */
t_list* lista_huecos    = NULL;   /* t_hueco* */
int fd_kernel_scheduler = -1;

/* ── SWAP (administrado por Kernel Memory) ── */
int      fd_swap             = -1;
uint32_t swap_block_size     = 0;
uint32_t swap_cant_bloques   = 0;
bool*    swap_bloques_libres = NULL;   /* true = libre */
/* Serializa el acceso al socket de SWAP y al mapa de bloques libres. */
pthread_mutex_t mutex_swap = PTHREAD_MUTEX_INITIALIZER;

pthread_mutex_t mutex_lista_procesos = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_memoria        = PTHREAD_MUTEX_INITIALIZER; /* lista_sticks + lista_huecos */
pthread_mutex_t mutex_ks_write       = PTHREAD_MUTEX_INITIALIZER; /* writes to fd_kernel_scheduler */

/* ── Auxiliares: procesos ─────────────────────────────────────────── */

static t_proceso* buscar_proceso(uint32_t pid) {
    for (int i = 0; i < list_size(lista_procesos); i++) {
        t_proceso* p = list_get(lista_procesos, i);
        if (p->pid == pid) return p;
    }
    return NULL;
}

static char** cargar_instrucciones(const char* ruta, int* cantidad) {
    FILE* f = fopen(ruta, "r");
    if (!f) {
        log_error(logger, "No se pudo abrir: %s", ruta);
        *cantidad = 0;
        return NULL;
    }
    char** instrucciones = malloc(sizeof(char*) * 1000);
    int n = 0;
    char linea[512];
    while (fgets(linea, sizeof(linea), f) && n < 999) {
        int len = strlen(linea);
        if (len > 0 && linea[len-1] == '\n') linea[--len] = '\0';
        if (len == 0 || linea[0] == '#') continue;
        instrucciones[n] = malloc(len + 1);
        strcpy(instrucciones[n], linea);
        n++;
    }
    instrucciones[n] = NULL;
    *cantidad = n;
    fclose(f);
    return instrucciones;
}

/* ── Auxiliares: segmentos ─────────────────────────────────────────── */

static t_segmento* buscar_segmento(t_proceso* proc, uint32_t seg_id) {
    for (int i = 0; i < list_size(proc->tabla_segmentos); i++) {
        t_segmento* s = list_get(proc->tabla_segmentos, i);
        if (s->id == seg_id) return s;
    }
    return NULL;
}

/* ── Auxiliares: huecos ──────────────────────────────────────────── */

/* Caller must hold mutex_memoria */
static uint32_t total_libre(void) {
    uint32_t t = 0;
    for (int i = 0; i < list_size(lista_huecos); i++) {
        t_hueco* h = list_get(lista_huecos, i);
        t += h->tamanio;
    }
    return t;
}

/* Allocate 'tamanio' bytes: best/worst fit.
   Returns base address on success, UINT32_MAX on failure.
   Caller must hold mutex_memoria. */
static uint32_t asignar_hueco(uint32_t tamanio) {
    const char* strategy = config_get_string_value(config_global, "ALLOCATION_STRATEGY");
    bool worst = (strategy && strcmp(strategy, "WORST") == 0);

    int idx_mejor = -1;
    t_hueco* mejor = NULL;
    for (int i = 0; i < list_size(lista_huecos); i++) {
        t_hueco* h = list_get(lista_huecos, i);
        if (h->tamanio >= tamanio) {
            bool es_mejor;
            if (worst)
                es_mejor = (mejor == NULL || h->tamanio > mejor->tamanio);
            else
                es_mejor = (mejor == NULL || h->tamanio < mejor->tamanio);
            if (es_mejor) { mejor = h; idx_mejor = i; }
        }
    }
    if (mejor == NULL) return UINT32_MAX;

    uint32_t base = mejor->base;
    mejor->base   += tamanio;
    mejor->tamanio -= tamanio;
    if (mejor->tamanio == 0) {
        list_remove(lista_huecos, idx_mejor);
        free(mejor);
    }
    return base;
}

/* Free a hole and merge with neighbors.
   Caller must hold mutex_memoria. */
static void liberar_hueco(uint32_t base, uint32_t tamanio) {
    t_hueco* pred = NULL;
    t_hueco* succ = NULL;
    int pred_idx = -1, succ_idx = -1;

    for (int i = 0; i < list_size(lista_huecos); i++) {
        t_hueco* h = list_get(lista_huecos, i);
        if (h->base + h->tamanio == base)   { pred = h; pred_idx = i; }
        if (base + tamanio == h->base)      { succ = h; succ_idx = i; }
    }

    if (pred && succ) {
        pred->tamanio += tamanio + succ->tamanio;
        list_remove(lista_huecos, succ_idx);
        free(succ);
    } else if (pred) {
        pred->tamanio += tamanio;
    } else if (succ) {
        succ->base     = base;
        succ->tamanio += tamanio;
    } else {
        t_hueco* h = malloc(sizeof(t_hueco));
        h->base = base; h->tamanio = tamanio;
        list_add(lista_huecos, h);
    }
}

/* ── Auxiliares: stick I/O ──────────────────────────────────────── */

static t_memory_stick_info* buscar_stick(uint32_t dir_fisica) {
    for (int i = 0; i < list_size(lista_sticks); i++) {
        t_memory_stick_info* s = list_get(lista_sticks, i);
        if (dir_fisica >= s->base_global && dir_fisica < s->base_global + s->tamanio)
            return s;
    }
    return NULL;
}

/* Raw stick read: caller holds stick->mutex_io */
static int stick_leer_raw(t_memory_stick_info* stick, uint32_t dir_local, uint32_t tamanio, void* out) {
    t_paquete* pkt = crear_paquete(LEER_MEMORIA);
    agregar_a_paquete(pkt, &dir_local, sizeof(uint32_t));
    agregar_a_paquete(pkt, &tamanio,   sizeof(uint32_t));
    enviar_paquete(pkt, stick->fd);
    eliminar_paquete(pkt);

    int cod = recibir_operacion(stick->fd);
    if (cod != IO_FINALIZADA) return -1;
    int tam = 0;
    void* buf = recibir_buffer(&tam, stick->fd);
    if (!buf || tam < (int)(sizeof(int) + tamanio)) { free(buf); return -1; }
    memcpy(out, (char*)buf + sizeof(int), tamanio);
    free(buf);
    return 0;
}

/* Raw stick write: caller holds stick->mutex_io */
static int stick_escribir_raw(t_memory_stick_info* stick, uint32_t dir_local, uint32_t tamanio, const void* datos) {
    t_paquete* pkt = crear_paquete(ESCRIBIR_MEMORIA);
    agregar_a_paquete(pkt, &dir_local, sizeof(uint32_t));
    agregar_a_paquete(pkt, &tamanio,   sizeof(uint32_t));
    agregar_a_paquete(pkt, (void*)datos, tamanio);
    enviar_paquete(pkt, stick->fd);
    eliminar_paquete(pkt);

    int cod = recibir_operacion(stick->fd);
    if (cod != IO_FINALIZADA) return -1;
    int tam = 0;
    void* buf = recibir_buffer(&tam, stick->fd);
    free(buf);
    return 0;
}

static int leer_de_stick(uint32_t dir_fisica, uint32_t tamanio, void* out) {
    uint32_t offset = 0;

    while (tamanio > 0) {
        pthread_mutex_lock(&mutex_memoria);
        t_memory_stick_info* stick = buscar_stick(dir_fisica);
        if (!stick) {
            pthread_mutex_unlock(&mutex_memoria);
            log_error(logger, "LEER: sin stick para dir_fisica %u", dir_fisica);
            return -1;
        }

        /* 1. Calculamos cuántos bytes podemos leer en ESTE stick como máximo */
        uint32_t dir_local = dir_fisica - stick->base_global;
        uint32_t bytes_disponibles_en_stick = stick->tamanio - dir_local;
        uint32_t bytes_a_leer = (tamanio < bytes_disponibles_en_stick) ? tamanio : bytes_disponibles_en_stick;

        /* 2. Tomamos el mutex del stick y SOLTAMOS el global de memoria para no hacer cuello de botella */
        pthread_mutex_lock(&stick->mutex_io);
        pthread_mutex_unlock(&mutex_memoria);

        /* 3. Leemos el fragmento directamente en el offset correspondiente del buffer de salida */
        int r = stick_leer_raw(stick, dir_local, bytes_a_leer, (char*)out + offset);
        pthread_mutex_unlock(&stick->mutex_io);

        if (r == -1) {
            log_error(logger, "LEER: falló lectura de %u bytes en stick FD %d (dir_fisica %u)", bytes_a_leer, stick->fd, dir_fisica);
            return -1;
        }

        /* 4. Avanzamos los punteros y restamos lo que ya leímos para la próxima vuelta del while */
        dir_fisica += bytes_a_leer;
        offset     += bytes_a_leer;
        tamanio    -= bytes_a_leer;
    }
    return 0;
}

/* Public stick write: soporta escrituras que abarcan múltiples Memory Sticks */
static int escribir_en_stick(uint32_t dir_fisica, uint32_t tamanio, const void* datos) {
    uint32_t offset = 0;

    while (tamanio > 0) {
        pthread_mutex_lock(&mutex_memoria);
        t_memory_stick_info* stick = buscar_stick(dir_fisica);
        if (!stick) {
            pthread_mutex_unlock(&mutex_memoria);
            log_error(logger, "ESCRIBIR: sin stick para dir_fisica %u", dir_fisica);
            return -1;
        }

        /* 1. Calculamos cuántos bytes entran en ESTE stick como máximo */
        uint32_t dir_local = dir_fisica - stick->base_global;
        uint32_t bytes_disponibles_en_stick = stick->tamanio - dir_local;
        uint32_t bytes_a_escribir = (tamanio < bytes_disponibles_en_stick) ? tamanio : bytes_disponibles_en_stick;

        /* 2. Tomamos el mutex del stick y soltamos el global */
        pthread_mutex_lock(&stick->mutex_io);
        pthread_mutex_unlock(&mutex_memoria);

        /* 3. Escribimos mandando el puntero desplazado (datos + offset) */
        int r = stick_escribir_raw(stick, dir_local, bytes_a_escribir, (const char*)datos + offset);
        pthread_mutex_unlock(&stick->mutex_io);

        if (r == -1) {
            log_error(logger, "ESCRIBIR: falló escritura de %u bytes en stick FD %d (dir_fisica %u)", bytes_a_escribir, stick->fd, dir_fisica);
            return -1;
        }

        /* 4. Avanzamos para la próxima vuelta */
        dir_fisica += bytes_a_escribir;
        offset     += bytes_a_escribir;
        tamanio    -= bytes_a_escribir;
    }
    return 0;
}

/* ── Auxiliares: I/O de usuario por dirección lógica ─────────────────
   STDIN/STDOUT llegan desde el KS con dirección LÓGICA. La traducción a
   física se hace acá, con la tabla de segmentos VIGENTE, y la operación se
   parte entre Memory Sticks si el rango cruza un borde. El caller sostiene
   mutex_lista_procesos durante toda la operación para que el segmento no se
   mueva (compactación / suspensión) entre la traducción y el acceso real. */

/* Traduce pid+dir_logica -> dir_fisica. Caller sostiene mutex_lista_procesos.
   Devuelve 0 y setea *fisica, o -1 si el proceso/segmento no existe o la
   operación excede el límite del segmento (SEG_FAULT). */
static int traducir_logica_a_fisica(uint32_t pid, uint32_t dir_logica, uint32_t tamanio, uint32_t* fisica) {
    int seg_max = config_get_int_value(config_global, "SEGMENT_MAX_SIZE");
    t_proceso* proc = buscar_proceso(pid);
    if (!proc) return -1;
    uint32_t seg_id = dir_logica / seg_max;
    uint32_t offset = dir_logica % seg_max;
    t_segmento* seg = buscar_segmento(proc, seg_id);
    if (!seg || offset + tamanio > seg->limite) return -1;
    *fisica = seg->base + offset;
    return 0;
}

/* Escribe (escribir=true) o lee 'tamanio' bytes contiguos desde 'fisica',
   partiendo la operación por Memory Stick. Caller sostiene mutex_lista_procesos. */
static int io_usuario_fisica(uint32_t fisica, uint32_t tamanio, void* datos, bool escribir) {
    uint32_t restante = tamanio, desp = 0;
    while (restante > 0) {
        pthread_mutex_lock(&mutex_memoria);
        t_memory_stick_info* stick = buscar_stick(fisica);
        uint32_t fin_stick = stick ? stick->base_global + stick->tamanio : 0;
        pthread_mutex_unlock(&mutex_memoria);
        if (!stick) { log_error(logger, "IO usuario: sin stick para física %u", fisica); return -1; }
        uint32_t chunk = (fisica + restante <= fin_stick) ? restante : (fin_stick - fisica);
        int r = escribir
            ? escribir_en_stick(fisica, chunk, (char*)datos + desp)
            : leer_de_stick(fisica, chunk, (char*)datos + desp);
        if (r != 0) return -1;
        fisica += chunk; desp += chunk; restante -= chunk;
    }
    return 0;
}

/* ── SWAP: administración de bloques ─────────────────────────────── */

/* Asigna un bloque de SWAP libre. Devuelve su número o UINT32_MAX. */
static uint32_t asignar_bloque_swap(void) {
    pthread_mutex_lock(&mutex_swap);
    uint32_t elegido = UINT32_MAX;
    for (uint32_t i = 0; i < swap_cant_bloques; i++) {
        if (swap_bloques_libres[i]) {
            swap_bloques_libres[i] = false;
            elegido = i;
            break;
        }
    }
    pthread_mutex_unlock(&mutex_swap);
    return elegido;
}

static void liberar_bloque_swap(uint32_t num) {
    pthread_mutex_lock(&mutex_swap);
    if (num < swap_cant_bloques) swap_bloques_libres[num] = true;
    pthread_mutex_unlock(&mutex_swap);
}

/* Escribe un bloque completo en SWAP (padding a swap_block_size). 0 si OK. */
static int swap_escribir_bloque(uint32_t num_bloque, const void* datos, uint32_t tam_util) {
    if (fd_swap < 0) { log_error(logger, "SWAP no conectado"); return -1; }

    void* bloque = malloc(swap_block_size);
    memset(bloque, 0, swap_block_size);
    memcpy(bloque, datos, tam_util > swap_block_size ? swap_block_size : tam_util);

    pthread_mutex_lock(&mutex_swap);
    t_paquete* pkt = crear_paquete(ESCRIBIR_BLOQUE);
    agregar_int_a_paquete(pkt, (int)num_bloque);
    agregar_a_paquete(pkt, bloque, swap_block_size);
    enviar_paquete(pkt, fd_swap);
    eliminar_paquete(pkt);
    free(bloque);

    int r = -1;
    int cod = recibir_operacion(fd_swap);
    if (cod == ESCRIBIR_BLOQUE) {
        t_list* campos = recibir_paquete(fd_swap);
        if (campos && list_size(campos) >= 1 && *(int*)list_get(campos, 0) == 1) r = 0;
        if (campos) list_destroy_and_destroy_elements(campos, free);
    } else {
        log_error(logger, "SWAP: respuesta inesperada a ESCRIBIR_BLOQUE: %d", cod);
        if (cod == -1) fd_swap = -1;
    }
    pthread_mutex_unlock(&mutex_swap);
    return r;
}

/* Lee un bloque completo de SWAP hacia 'out' (swap_block_size bytes). 0 si OK. */
static int swap_leer_bloque(uint32_t num_bloque, void* out) {
    if (fd_swap < 0) { log_error(logger, "SWAP no conectado"); return -1; }

    pthread_mutex_lock(&mutex_swap);
    t_paquete* pkt = crear_paquete(LEER_BLOQUE);
    agregar_int_a_paquete(pkt, (int)num_bloque);
    enviar_paquete(pkt, fd_swap);
    eliminar_paquete(pkt);

    int r = -1;
    int cod = recibir_operacion(fd_swap);
    if (cod == LEER_BLOQUE) {
        t_list* campos = recibir_paquete(fd_swap);
        if (campos && list_size(campos) >= 1) {
            memcpy(out, list_get(campos, 0), swap_block_size);
            r = 0;
        }
        if (campos) list_destroy_and_destroy_elements(campos, free);
    } else {
        log_error(logger, "SWAP: respuesta inesperada a LEER_BLOQUE: %d", cod);
        if (cod == -1) fd_swap = -1;
    }
    pthread_mutex_unlock(&mutex_swap);
    return r;
}

static int io_usuario_swap(t_proceso* proc, uint32_t dir_logica, uint32_t tamanio,
                           void* datos, bool escribir) {
    if (swap_block_size == 0) return -1;

    int seg_max = config_get_int_value(config_global, "SEGMENT_MAX_SIZE");
    uint32_t seg_id = dir_logica / seg_max;
    uint32_t offset = dir_logica % seg_max;

    t_segmento_swap* sw = NULL;
    for (int i = 0; i < list_size(proc->segmentos_en_swap); i++) {
        t_segmento_swap* s = list_get(proc->segmentos_en_swap, i);
        if (s->id == seg_id) { sw = s; break; }
    }
    if (!sw || offset + tamanio > sw->limite) return -1;

    void* bloque = malloc(swap_block_size);
    uint32_t restante = tamanio, desp = 0;

    while (restante > 0) {
        uint32_t idx        = (offset + desp) / swap_block_size;
        uint32_t off_bloque = (offset + desp) % swap_block_size;
        uint32_t chunk      = swap_block_size - off_bloque;
        if (chunk > restante) chunk = restante;

        if (idx >= (uint32_t)list_size(sw->bloques)) { free(bloque); return -1; }
        uint32_t num = *(uint32_t*)list_get(sw->bloques, idx);

        /* Leemos el bloque completo siempre: para escribir hacemos
           lectura-modificación-escritura y así no pisamos el resto del bloque. */
        if (swap_leer_bloque(num, bloque) != 0) { free(bloque); return -1; }

        if (escribir) {
            memcpy((char*)bloque + off_bloque, (char*)datos + desp, chunk);
            if (swap_escribir_bloque(num, bloque, swap_block_size) != 0) {
                free(bloque);
                return -1;
            }
        } else {
            memcpy((char*)datos + desp, (char*)bloque + off_bloque, chunk);
        }

        desp     += chunk;
        restante -= chunk;
    }

    free(bloque);
    return 0;
}

static void destruir_segmento_swap(void* elem) {
    t_segmento_swap* s = elem;
    if (!s) return;
    if (s->bloques) list_destroy_and_destroy_elements(s->bloques, free);
    free(s);
}

/* ── SWAP: suspensión / des-suspensión ───────────────────────────── */

/* Mueve todos los segmentos del Proceso desde los Memory Sticks a SWAP,
   liberando la memoria principal. Devuelve 0 si OK.
   Se asume el Proceso desalojado (no ejecutando). */
static int suspender_proceso(uint32_t pid) {
    pthread_mutex_lock(&mutex_lista_procesos);
    t_proceso* proc = buscar_proceso(pid);
    if (!proc) {
        pthread_mutex_unlock(&mutex_lista_procesos);
        log_error(logger, "SUSPENDER: PID %u no encontrado", pid);
        return -1;
    }
    if (proc->suspendido) {
        pthread_mutex_unlock(&mutex_lista_procesos);
        log_warning(logger, "SUSPENDER: PID %u ya estaba suspendido", pid);
        return 0;
    }

    int cant_segs = list_size(proc->tabla_segmentos);
    for (int i = 0; i < cant_segs; i++) {
        t_segmento* seg = list_get(proc->tabla_segmentos, i);

        /* 1. Leer el contenido del segmento desde los Memory Sticks
              (partido por stick: el segmento puede abarcar varios). */
        void* datos = malloc(seg->limite ? seg->limite : 1);
        if (seg->limite > 0) io_usuario_fisica(seg->base, seg->limite, datos, false);

        /* 2. Repartir en bloques de SWAP (1 bloque = swap_block_size). */
        uint32_t n_bloques = (seg->limite + swap_block_size - 1) / swap_block_size;
        if (n_bloques == 0) n_bloques = 1;   /* segmento de tamaño 0 → 1 bloque vacío */

        t_segmento_swap* sw = malloc(sizeof(t_segmento_swap));
        sw->id      = seg->id;
        sw->limite  = seg->limite;
        sw->bloques = list_create();

        for (uint32_t b = 0; b < n_bloques; b++) {
            uint32_t bloque = asignar_bloque_swap();
            if (bloque == UINT32_MAX) {
                log_error(logger, "SUSPENDER: sin bloques de SWAP para PID %u seg %u", pid, seg->id);
                free(datos);
                destruir_segmento_swap(sw);
                pthread_mutex_unlock(&mutex_lista_procesos);
                return -1;
            }
            uint32_t offset   = b * swap_block_size;
            uint32_t tam_util = (offset + swap_block_size <= seg->limite)
                                    ? swap_block_size
                                    : (seg->limite > offset ? seg->limite - offset : 0);
            swap_escribir_bloque(bloque, (char*)datos + offset, tam_util);

            uint32_t* pn = malloc(sizeof(uint32_t));
            *pn = bloque;
            list_add(sw->bloques, pn);
        }
        free(datos);

        /* 3. Liberar la memoria principal ocupada por el segmento. */
        pthread_mutex_lock(&mutex_memoria);
        liberar_hueco(seg->base, seg->limite);
        pthread_mutex_unlock(&mutex_memoria);

        list_add(proc->segmentos_en_swap, sw);
    }

    /* 4. Vaciar la tabla de segmentos en memoria principal. */
    while (!list_is_empty(proc->tabla_segmentos)) {
        free(list_remove(proc->tabla_segmentos, 0));
    }
    proc->suspendido = true;
    pthread_mutex_unlock(&mutex_lista_procesos);

    log_info(logger, "## PID: %u - Proceso suspendido (%d segmentos movidos a SWAP)", pid, cant_segs);
    return 0;
}

/* Restaura todos los segmentos del Proceso desde SWAP a la memoria principal,
   usando el algoritmo de búsqueda de huecos. Devuelve 0 si OK.
   Si algún segmento no entra, hace rollback y devuelve -1. */
static int dessuspender_proceso(uint32_t pid) {
    pthread_mutex_lock(&mutex_lista_procesos);
    t_proceso* proc = buscar_proceso(pid);
    if (!proc) {
        pthread_mutex_unlock(&mutex_lista_procesos);
        log_error(logger, "DES-SUSPENDER: PID %u no encontrado", pid);
        return -1;
    }
    if (!proc->suspendido) {
        pthread_mutex_unlock(&mutex_lista_procesos);
        log_warning(logger, "DES-SUSPENDER: PID %u no estaba suspendido", pid);
        return 0;
    }

    t_list* recreados = list_create();   /* t_segmento* ya ubicados, para rollback */

    int cant = list_size(proc->segmentos_en_swap);
    for (int i = 0; i < cant; i++) {
        t_segmento_swap* sw = list_get(proc->segmentos_en_swap, i);

        /* 1. Buscar un hueco en memoria principal para el segmento. */
        pthread_mutex_lock(&mutex_memoria);
        uint32_t base = asignar_hueco(sw->limite ? sw->limite : 0);
        pthread_mutex_unlock(&mutex_memoria);

        if (base == UINT32_MAX && sw->limite > 0) {
            log_error(logger, "DES-SUSPENDER: sin hueco para PID %u seg %u (%u bytes) - rollback",
                      pid, sw->id, sw->limite);
            /* Rollback: liberar los segmentos ya recreados. */
            for (int k = 0; k < list_size(recreados); k++) {
                t_segmento* r = list_get(recreados, k);
                pthread_mutex_lock(&mutex_memoria);
                liberar_hueco(r->base, r->limite);
                pthread_mutex_unlock(&mutex_memoria);
                free(r);
            }
            list_destroy(recreados);
            pthread_mutex_unlock(&mutex_lista_procesos);
            return -1;
        }

        /* 2. Traer los bloques desde SWAP y escribirlos en los sticks. */
        void* datos = malloc(swap_block_size);
        for (int b = 0; b < list_size(sw->bloques); b++) {
            uint32_t num_bloque = *(uint32_t*)list_get(sw->bloques, b);
            swap_leer_bloque(num_bloque, datos);

            uint32_t offset   = (uint32_t)b * swap_block_size;
            uint32_t tam_util = (offset + swap_block_size <= sw->limite)
                                    ? swap_block_size
                                    : (sw->limite > offset ? sw->limite - offset : 0);
            if (tam_util > 0) io_usuario_fisica(base + offset, tam_util, datos, true);
        }
        free(datos);

        /* 3. Recrear la entrada en la tabla de segmentos. */
        t_segmento* seg = malloc(sizeof(t_segmento));
        seg->id = sw->id; seg->base = base; seg->limite = sw->limite;
        list_add(recreados, seg);
    }

    /* 4. Confirmar: mover los segmentos recreados a la tabla y liberar SWAP. */
    for (int i = 0; i < list_size(recreados); i++) {
        list_add(proc->tabla_segmentos, list_get(recreados, i));
    }
    list_destroy(recreados);

    for (int i = 0; i < list_size(proc->segmentos_en_swap); i++) {
        t_segmento_swap* sw = list_get(proc->segmentos_en_swap, i);
        for (int b = 0; b < list_size(sw->bloques); b++)
            liberar_bloque_swap(*(uint32_t*)list_get(sw->bloques, b));
    }
    list_clean_and_destroy_elements(proc->segmentos_en_swap, destruir_segmento_swap);
    proc->suspendido = false;
    pthread_mutex_unlock(&mutex_lista_procesos);

    log_info(logger, "## PID: %u - Proceso des-suspendido (%d segmentos restaurados)", pid, cant);
    return 0;
}

/* ── Compactación ────────────────────────────────────────────────── */

typedef struct { t_segmento* seg; } t_seg_ref;

static int cmp_seg_base(void* a, void* b) {
    return (int)(((t_seg_ref*)a)->seg->base - ((t_seg_ref*)b)->seg->base);
}

/* Compactar: debe llamarse con CPUs desalojadas (no hay I/O concurrente).
   No toma mutex_lista_procesos ni mutex_memoria internamente para evitar
   deadlock con las funciones de I/O que los toman. */
static void compactar(void) {
    int delay_ms = config_get_int_value(config_global, "COMPACTION_DELAY");
    if (delay_ms > 0) usleep(delay_ms * 1000);

    /* Recopilar todos los segmentos */
    t_list* refs = list_create();
    pthread_mutex_lock(&mutex_lista_procesos);
    for (int i = 0; i < list_size(lista_procesos); i++) {
        t_proceso* proc = list_get(lista_procesos, i);
        for (int j = 0; j < list_size(proc->tabla_segmentos); j++) {
            t_seg_ref* r = malloc(sizeof(t_seg_ref));
            r->seg = list_get(proc->tabla_segmentos, j);
            list_add(refs, r);
        }
    }
    pthread_mutex_unlock(&mutex_lista_procesos);

    /* Ordenar por base actual (bubble sort simple) */
    int n = list_size(refs);
    for (int i = 0; i < n-1; i++) {
        for (int j = 0; j < n-1-i; j++) {
            t_seg_ref* a = list_get(refs, j);
            t_seg_ref* b = list_get(refs, j+1);
            if (a->seg->base > b->seg->base) {
                list_replace(refs, j,   b);
                list_replace(refs, j+1, a);
            }
        }
    }

    /* Mover segmentos al inicio */
    uint32_t nueva_base = 0;
    for (int i = 0; i < n; i++) {
        t_seg_ref* r = list_get(refs, i);
        t_segmento* seg = r->seg;
        if (seg->base != nueva_base && seg->limite > 0) {
            void* tmp = malloc(seg->limite);
            if (tmp) {
                io_usuario_fisica(seg->base, seg->limite, tmp, false);
                io_usuario_fisica(nueva_base, seg->limite, tmp, true);
                free(tmp);
            }
            pthread_mutex_lock(&mutex_lista_procesos);
            seg->base = nueva_base;
            pthread_mutex_unlock(&mutex_lista_procesos);
        }
        nueva_base += seg->limite;
    }

    /* Reconstruir lista de huecos: un hueco al final */
    pthread_mutex_lock(&mutex_memoria);
    while (!list_is_empty(lista_huecos)) {
        free(list_remove(lista_huecos, 0));
    }
    uint32_t total_mem = 0;
    for (int i = 0; i < list_size(lista_sticks); i++) {
        t_memory_stick_info* s = list_get(lista_sticks, i);
        total_mem += s->tamanio;
    }
    if (total_mem > nueva_base) {
        t_hueco* h = malloc(sizeof(t_hueco));
        h->base    = nueva_base;
        h->tamanio = total_mem - nueva_base;
        list_add(lista_huecos, h);
    }
    pthread_mutex_unlock(&mutex_memoria);

    list_destroy_and_destroy_elements(refs, free);
    log_info(logger, "## Compactación finalizada");
}

/* ── Handler: CPU ───────────────────────────────────────────────── */

void atender_cpu(int client_fd) {
    while (1) {
        int cod_op = recibir_operacion(client_fd);
        if (cod_op == -1) { log_info(logger, "CPU desconectada"); break; }

        switch (cod_op) {

        case PEDIR_INSTRUCCION: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, client_fd);
            if (!buf) break;
            int desp = 0;
            int t0; memcpy(&t0, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t pid; memcpy(&pid, buf+desp, t0); desp += t0;
            int t1; memcpy(&t1, buf+desp, sizeof(int)); desp += sizeof(int);
            int pc;  memcpy(&pc,  buf+desp, t1);
            free(buf);

            pthread_mutex_lock(&mutex_lista_procesos);
            t_proceso* proc = buscar_proceso(pid);
            char* instr = NULL;
            if (proc && pc >= 0 && pc < proc->num_instrucciones) {
                instr = malloc(strlen(proc->instrucciones[pc]) + 1);
                strcpy(instr, proc->instrucciones[pc]);
            }
            pthread_mutex_unlock(&mutex_lista_procesos);

            if (!instr) { instr = malloc(5); strcpy(instr, "EXIT"); }

            int instruction_delay = config_get_int_value(config_global, "INSTRUCTION_DELAY");
            if (instruction_delay > 0) usleep(instruction_delay * 1000);

            log_info(logger, "## PID: %u - Obtener instrucción: %d - Instrucción: %s", pid, pc, instr);
            t_paquete* resp = crear_paquete(RESPUESTA_INSTRUCCION);
            agregar_a_paquete(resp, instr, strlen(instr));
            enviar_paquete(resp, client_fd);
            eliminar_paquete(resp);
            free(instr);
            break;
        }

        case PEDIR_CONTEXTO: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, client_fd);
            if (!buf) break;
            int desp = 0;
            int t0; memcpy(&t0, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t pid; memcpy(&pid, buf+desp, t0);
            free(buf);

            pthread_mutex_lock(&mutex_lista_procesos);
            t_proceso* proc = buscar_proceso(pid);
            if (!proc) {
                pthread_mutex_unlock(&mutex_lista_procesos);
                log_error(logger, "PEDIR_CONTEXTO: PID %u no encontrado", pid);
                break;
            }
            t_registros_cpu ctx = proc->contexto;
            int num_segs = list_size(proc->tabla_segmentos);
            t_segmento* segs_copia = num_segs > 0 ? malloc(sizeof(t_segmento) * num_segs) : NULL;
            for (int i = 0; i < num_segs; i++) {
                segs_copia[i] = *(t_segmento*)list_get(proc->tabla_segmentos, i);
            }
            pthread_mutex_unlock(&mutex_lista_procesos);

            int seg_max = config_get_int_value(config_global, "SEGMENT_MAX_SIZE");

            t_paquete* resp = crear_paquete(PEDIR_CONTEXTO);
            agregar_a_paquete(resp, &ctx, sizeof(t_registros_cpu));
            agregar_int_a_paquete(resp, num_segs);
            agregar_int_a_paquete(resp, seg_max);
            for (int i = 0; i < num_segs; i++)
                agregar_a_paquete(resp, &segs_copia[i], sizeof(t_segmento));
            enviar_paquete(resp, client_fd);
            eliminar_paquete(resp);
            free(segs_copia);

            log_debug(logger, "## PID: %u - Contexto enviado (%d segmentos)", pid, num_segs);
            break;
        }

        case ACTUALIZAR_CONTEXTO: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, client_fd);
            if (!buf) break;
            int desp = 0;
            int t0; memcpy(&t0, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t pid; memcpy(&pid, buf+desp, t0); desp += t0;
            int t1; memcpy(&t1, buf+desp, sizeof(int)); desp += sizeof(int);
            t_registros_cpu ctx; memcpy(&ctx, buf+desp, sizeof(t_registros_cpu));
            free(buf);

            pthread_mutex_lock(&mutex_lista_procesos);
            t_proceso* proc = buscar_proceso(pid);
            if (proc) proc->contexto = ctx;
            pthread_mutex_unlock(&mutex_lista_procesos);
            log_debug(logger, "## PID: %u - Contexto actualizado", pid);
            break;
        }

        /* NOTA: LEER_MEMORIA/ESCRIBIR_MEMORIA físicos ya NO los maneja la CPU
           contra KM: desde la conexión directa CPU→Memory Stick, la CPU rutea
           MOV_IN/MOV_OUT/COPY_MEM directo a los sticks. Los accesos de usuario
           (STDIN/STDOUT) los maneja atender_ks() con traducción lógica→física. */

        case INFO_MEMORIA: {
            /* La CPU pide el mapa global de Memory Sticks para conectarse
               directamente a ellos. Respondemos, por cada stick registrado:
               base_global, tamanio, ip, puerto. */
            int tam = 0;
            void* buf = recibir_buffer(&tam, client_fd);
            free(buf);

            pthread_mutex_lock(&mutex_memoria);
            int cant = list_size(lista_sticks);
            t_paquete* resp = crear_paquete(INFO_MEMORIA);
            agregar_int_a_paquete(resp, cant);
            for (int i = 0; i < cant; i++) {
                t_memory_stick_info* s = list_get(lista_sticks, i);
                agregar_int_a_paquete(resp, (int)s->base_global);
                agregar_int_a_paquete(resp, (int)s->tamanio);
                agregar_string_a_paquete(resp, s->ip);
                agregar_string_a_paquete(resp, s->puerto);
            }
            pthread_mutex_unlock(&mutex_memoria);

            enviar_paquete(resp, client_fd);
            eliminar_paquete(resp);
            log_info(logger, "## Mapa de %d Memory Stick(s) enviado a la CPU", cant);
            break;
        }

        default:
            log_warning(logger, "CPU: operación desconocida %d", cod_op);
            break;
        }
    }
}

/* ── Handler: Kernel Scheduler ──────────────────────────────────── */

static void atender_ks(int client_fd) {
    fd_kernel_scheduler = client_fd;
    log_info(logger, "## Kernel Scheduler Conectado - FD del socket: %u", fd_kernel_scheduler);

    while (1) {
        int cod_op = recibir_operacion(client_fd);
        if (cod_op == -1) {
            log_info(logger, "Kernel Scheduler desconectado");
            fd_kernel_scheduler = -1;
            break;
        }

        switch (cod_op) {

        case REGISTRAR_PROCESO: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, client_fd);
            if (!buf) break;
            int desp = 0;
            int t0; memcpy(&t0, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t pid; memcpy(&pid, buf+desp, t0); desp += t0;
            int t1; memcpy(&t1, buf+desp, sizeof(int)); desp += sizeof(int);
            char* path = malloc(t1 + 1);
            memcpy(path, buf+desp, t1); path[t1] = '\0';
            free(buf);

            char* base_path = config_get_string_value(config_global, "SCRIPTS_BASEPATH");
            char ruta[512];
            if (path[0] == '/') snprintf(ruta, sizeof(ruta), "%s", path);
            else                snprintf(ruta, sizeof(ruta), "%s/%s", base_path, path);
            free(path);

            int cantidad = 0;
            char** instrs = cargar_instrucciones(ruta, &cantidad);

            t_proceso* proc = malloc(sizeof(t_proceso));
            proc->pid = pid;
            proc->instrucciones = instrs;
            proc->num_instrucciones = cantidad;
            memset(&proc->contexto, 0, sizeof(t_registros_cpu));
            proc->tabla_segmentos = list_create();
            proc->suspendido = false;
            proc->segmentos_en_swap = list_create();

            pthread_mutex_lock(&mutex_lista_procesos);
            list_add(lista_procesos, proc);
            pthread_mutex_unlock(&mutex_lista_procesos);

            log_info(logger, "## PID: %u - Proceso Creado", pid);
            break;
        }

        case CREAR_SEGMENTO: {
            t_list* campos = recibir_paquete(client_fd);
            if (!campos || list_size(campos) < 3) {
                if (campos) list_destroy_and_destroy_elements(campos, free);
                break;
            }
            uint32_t pid     = *(uint32_t*)list_get(campos, 0);
            uint32_t seg_id  = *(uint32_t*)list_get(campos, 1);
            uint32_t tamanio = *(uint32_t*)list_get(campos, 2);
            list_destroy_and_destroy_elements(campos, free);

            log_info(logger, "## PID: %u - Crear Segmento - ID: %u - Tamaño: %u", pid, seg_id, tamanio);

            /* Un segmento no puede superar SEGMENT_MAX_SIZE: el direccionamiento
               lógico es [nro de segmento | desplazamiento] con
               nro_segmento = dir_logica / SEGMENT_MAX_SIZE, así que un segmento
               más grande se solaparía con el siguiente número de segmento. */
            uint32_t seg_max = (uint32_t)config_get_int_value(config_global, "SEGMENT_MAX_SIZE");
            if (tamanio > seg_max) {
                log_error(logger, "## PID: %u - Segmento %u rechazado: %u bytes supera SEGMENT_MAX_SIZE (%u)",
                          pid, seg_id, tamanio, seg_max);

                pthread_mutex_lock(&mutex_ks_write);
                t_paquete* rechazo = crear_paquete(RESULTADO_CREAR_SEGMENTO);
                agregar_a_paquete(rechazo, &pid, sizeof(uint32_t));
                agregar_int_a_paquete(rechazo, 0);
                enviar_paquete(rechazo, client_fd);
                eliminar_paquete(rechazo);
                pthread_mutex_unlock(&mutex_ks_write);
                break;
            }

            pthread_mutex_lock(&mutex_memoria);
            uint32_t base = asignar_hueco(tamanio);
            pthread_mutex_unlock(&mutex_memoria);

            if (base == UINT32_MAX) {
                /* Revisar si es fragmentación externa */
                pthread_mutex_lock(&mutex_memoria);
                uint32_t libre = total_libre();
                pthread_mutex_unlock(&mutex_memoria);

                if (libre >= tamanio) {
                    /* Compactar */
                    log_info(logger, "## PID: %u - Memoria fragmentada, solicitando compactación", pid);

                    pthread_mutex_lock(&mutex_ks_write);
                    t_paquete* pkt = crear_paquete(SOLICITAR_COMPACTACION);
                    agregar_a_paquete(pkt, &pid, sizeof(uint32_t));
                    enviar_paquete(pkt, client_fd);
                    eliminar_paquete(pkt);
                    pthread_mutex_unlock(&mutex_ks_write);

                    /* Esperar CONFIRMAR_DESALOJO */
                    int resp_cod = recibir_operacion(client_fd);
                    if (resp_cod == CONFIRMAR_DESALOJO) {
                        int tam = 0;
                        void* buf = recibir_buffer(&tam, client_fd);
                        free(buf);

                        compactar();

                        pthread_mutex_lock(&mutex_ks_write);
                        t_paquete* fin = crear_paquete(FIN_COMPACTACION);
                        agregar_int_a_paquete(fin, 1);
                        enviar_paquete(fin, client_fd);
                        eliminar_paquete(fin);
                        pthread_mutex_unlock(&mutex_ks_write);

                        /* Reintentar */
                        pthread_mutex_lock(&mutex_memoria);
                        base = asignar_hueco(tamanio);
                        pthread_mutex_unlock(&mutex_memoria);
                    }
                }
            }

            int resultado;
            if (base != UINT32_MAX) {
                t_segmento* seg = malloc(sizeof(t_segmento));
                seg->id = seg_id; seg->base = base; seg->limite = tamanio;

                pthread_mutex_lock(&mutex_lista_procesos);
                t_proceso* proc = buscar_proceso(pid);
                if (proc) list_add(proc->tabla_segmentos, seg);
                else free(seg);
                pthread_mutex_unlock(&mutex_lista_procesos);

                log_info(logger, "## PID: %u - Segmento Creado %u - Tamaño: %u", pid, seg_id, tamanio);
                resultado = 1;
            } else {
                log_error(logger, "## PID: %u - Sin memoria para segmento %u (%u bytes)", pid, seg_id, tamanio);
                resultado = 0;
            }

            pthread_mutex_lock(&mutex_ks_write);
            t_paquete* resp = crear_paquete(RESULTADO_CREAR_SEGMENTO);
            agregar_a_paquete(resp, &pid, sizeof(uint32_t));
            agregar_int_a_paquete(resp, resultado);
            enviar_paquete(resp, client_fd);
            eliminar_paquete(resp);
            pthread_mutex_unlock(&mutex_ks_write);
            break;
        }

        case ELIMINAR_SEGMENTO: {
            t_list* campos = recibir_paquete(client_fd);
            if (!campos || list_size(campos) < 2) {
                if (campos) list_destroy_and_destroy_elements(campos, free);
                break;
            }
            uint32_t pid    = *(uint32_t*)list_get(campos, 0);
            uint32_t seg_id = *(uint32_t*)list_get(campos, 1);
            list_destroy_and_destroy_elements(campos, free);

            pthread_mutex_lock(&mutex_lista_procesos);
            t_proceso* proc = buscar_proceso(pid);
            if (proc) {
                t_segmento* seg = buscar_segmento(proc, seg_id);
                if (seg) {
                    list_remove_element(proc->tabla_segmentos, seg);
                    pthread_mutex_lock(&mutex_memoria);
                    liberar_hueco(seg->base, seg->limite);
                    pthread_mutex_unlock(&mutex_memoria);
                    log_info(logger, "## PID: %u - Segmento %u liberado (base: %u)", pid, seg_id, seg->base);
                    free(seg);
                }
            }
            pthread_mutex_unlock(&mutex_lista_procesos);
            break;
        }

        case FINALIZAR_PROCESO_KM: {
            t_list* campos = recibir_paquete(client_fd);
            if (!campos || list_size(campos) < 1) {
                if (campos) list_destroy_and_destroy_elements(campos, free);
                break;
            }
            uint32_t pid = *(uint32_t*)list_get(campos, 0);
            list_destroy_and_destroy_elements(campos, free);

            pthread_mutex_lock(&mutex_lista_procesos);
            t_proceso* proc = buscar_proceso(pid);
            if (proc) {
                /* Liberar todos los segmentos en memoria principal */
                while (!list_is_empty(proc->tabla_segmentos)) {
                    t_segmento* seg = list_remove(proc->tabla_segmentos, 0);
                    pthread_mutex_lock(&mutex_memoria);
                    liberar_hueco(seg->base, seg->limite);
                    pthread_mutex_unlock(&mutex_memoria);
                    free(seg);
                }
                list_destroy(proc->tabla_segmentos);

                /* Si estaba suspendido, liberar sus bloques de SWAP */
                for (int i = 0; i < list_size(proc->segmentos_en_swap); i++) {
                    t_segmento_swap* sw = list_get(proc->segmentos_en_swap, i);
                    for (int b = 0; b < list_size(sw->bloques); b++)
                        liberar_bloque_swap(*(uint32_t*)list_get(sw->bloques, b));
                }
                list_destroy_and_destroy_elements(proc->segmentos_en_swap, destruir_segmento_swap);

                /* Liberar instrucciones */
                if (proc->instrucciones) {
                    for (int i = 0; proc->instrucciones[i]; i++) free(proc->instrucciones[i]);
                    free(proc->instrucciones);
                }
                list_remove_element(lista_procesos, proc);
                free(proc);
                log_info(logger, "## PID: %u - Proceso finalizado en KM", pid);
            }
            pthread_mutex_unlock(&mutex_lista_procesos);
            break;
        }

        case SUSPENDER_PROCESO: {
            t_list* campos = recibir_paquete(client_fd);
            if (!campos || list_size(campos) < 1) {
                if (campos) list_destroy_and_destroy_elements(campos, free);
                break;
            }
            uint32_t pid = *(uint32_t*)list_get(campos, 0);
            list_destroy_and_destroy_elements(campos, free);

            int resultado = (suspender_proceso(pid) == 0) ? 1 : 0;

            pthread_mutex_lock(&mutex_ks_write);
            t_paquete* resp = crear_paquete(SUSPENDER_PROCESO);
            agregar_a_paquete(resp, &pid, sizeof(uint32_t));
            agregar_int_a_paquete(resp, resultado);
            enviar_paquete(resp, client_fd);
            eliminar_paquete(resp);
            pthread_mutex_unlock(&mutex_ks_write);
            break;
        }

        case DESSUSPENDER_PROCESO: {
            t_list* campos = recibir_paquete(client_fd);
            if (!campos || list_size(campos) < 1) {
                if (campos) list_destroy_and_destroy_elements(campos, free);
                break;
            }
            uint32_t pid = *(uint32_t*)list_get(campos, 0);
            list_destroy_and_destroy_elements(campos, free);

            int resultado = (dessuspender_proceso(pid) == 0) ? 1 : 0;

            pthread_mutex_lock(&mutex_ks_write);
            t_paquete* resp = crear_paquete(DESSUSPENDER_PROCESO);
            agregar_a_paquete(resp, &pid, sizeof(uint32_t));
            agregar_int_a_paquete(resp, resultado);
            enviar_paquete(resp, client_fd);
            eliminar_paquete(resp);
            pthread_mutex_unlock(&mutex_ks_write);
            break;
        }

        case ESCRIBIR_MEMORIA: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, client_fd);
            if (!buf) break; // ¡Crucial! Esto limpia el socket
            
            int desp = 0;
            
            int t0; memcpy(&t0, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t pid; memcpy(&pid, buf+desp, t0); desp += t0;
            
            int t1; memcpy(&t1, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t dir_logica; memcpy(&dir_logica, buf+desp, t1); desp += t1;

            int t2; memcpy(&t2, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t tamanio; memcpy(&tamanio, buf+desp, t2); desp += t2;

            int t3; memcpy(&t3, buf+desp, sizeof(int)); desp += sizeof(int);
            void* datos = buf + desp;

            // Traducción LÓGICA -> FÍSICA con la tabla vigente y escritura
            // partida por stick, todo bajo mutex_lista_procesos para que el
            // segmento no se mueva entre traducir y escribir.
            pthread_mutex_lock(&mutex_lista_procesos);
            t_proceso* proc_esc = buscar_proceso(pid);
            uint32_t dir_fisica = 0;
            if (proc_esc != NULL && proc_esc->suspendido) {
                /* El Proceso se suspendió mientras la IO estaba pendiente: su
                   memoria está en SWAP, así que escribimos ahí. Cuando se
                   des-suspenda, el dato vuelve con el segmento. */
                if (io_usuario_swap(proc_esc, dir_logica, tamanio, datos, true) == 0)
                    log_info(logger, "## PID: %u - Escritura en SWAP (Proceso suspendido) - Dir. Lógica: %u - Tamaño: %u", pid, dir_logica, tamanio);
                else
                    log_error(logger, "## PID: %u - Escritura fallida en SWAP - Dir. Lógica: %u - Tamaño: %u", pid, dir_logica, tamanio);
            } else if (traducir_logica_a_fisica(pid, dir_logica, tamanio, &dir_fisica) == 0) {
                log_info(logger, "## PID: %u - Escritura - Dir. Física: %u - Tamaño: %u", pid, dir_fisica, tamanio);
                io_usuario_fisica(dir_fisica, tamanio, datos, true);
            } else {
                log_error(logger, "## PID: %u - Escritura fallida (SEG_FAULT/proc inexistente) - Dir. Lógica: %u - Tamaño: %u", pid, dir_logica, tamanio);
            }
            pthread_mutex_unlock(&mutex_lista_procesos);
            free(buf);

            // Le respondemos al KS para destrabar el IoManager
            pthread_mutex_lock(&mutex_ks_write);
            t_paquete* resp = crear_paquete(IO_FINALIZADA);
            enviar_paquete(resp, client_fd);
            eliminar_paquete(resp);
            pthread_mutex_unlock(&mutex_ks_write);
            break;
        }

        case LEER_MEMORIA: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, client_fd);
            if (!buf) break; // ¡Crucial! Esto limpia el socket
            
            int desp = 0;
            
            int t0; memcpy(&t0, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t pid; memcpy(&pid, buf+desp, t0); desp += t0;
            
            int t1; memcpy(&t1, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t dir_logica; memcpy(&dir_logica, buf+desp, t1); desp += t1;

            int t2; memcpy(&t2, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t tamanio; memcpy(&tamanio, buf+desp, t2);
            free(buf);

            void* datos = malloc(tamanio);
            memset(datos, 0, tamanio);

            // Traducción LÓGICA -> FÍSICA con la tabla vigente y lectura
            // partida por stick, bajo mutex_lista_procesos (ver escritura).
            pthread_mutex_lock(&mutex_lista_procesos);
            t_proceso* proc_lec = buscar_proceso(pid);
            uint32_t dir_fisica = 0;
            if (proc_lec != NULL && proc_lec->suspendido) {
                /* Igual que en la escritura: si el Proceso está suspendido, sus
                   datos están en SWAP y no en los Memory Sticks. */
                if (io_usuario_swap(proc_lec, dir_logica, tamanio, datos, false) == 0)
                    log_info(logger, "## PID: %u - Lectura desde SWAP (Proceso suspendido) - Dir. Lógica: %u - Tamaño: %u", pid, dir_logica, tamanio);
                else
                    log_error(logger, "## PID: %u - Lectura fallida en SWAP - Dir. Lógica: %u - Tamaño: %u", pid, dir_logica, tamanio);
            } else if (traducir_logica_a_fisica(pid, dir_logica, tamanio, &dir_fisica) == 0) {
                log_info(logger, "## PID: %u - Lectura - Dir. Física: %u - Tamaño: %u", pid, dir_fisica, tamanio);
                io_usuario_fisica(dir_fisica, tamanio, datos, false);
            } else {
                log_error(logger, "## PID: %u - Lectura fallida (SEG_FAULT/proc inexistente) - Dir. Lógica: %u - Tamaño: %u", pid, dir_logica, tamanio);
            }
            pthread_mutex_unlock(&mutex_lista_procesos);

            // Le devolvemos el texto leído al KS
            pthread_mutex_lock(&mutex_ks_write);
            t_paquete* resp = crear_paquete(IO_FINALIZADA);
            agregar_a_paquete(resp, datos, tamanio);
            enviar_paquete(resp, client_fd);
            eliminar_paquete(resp);
            pthread_mutex_unlock(&mutex_ks_write);
            
            free(datos);
            break;
        }

        default:
            log_warning(logger, "KS: operación desconocida %d", cod_op);
            break;
        }
    }
}

/* ── Handler: Memory Stick ──────────────────────────────────────── */

static void atender_memory_stick(int client_fd, const char* identificador) {
    /* Identificador esperado: "tamanio;puerto_escucha". */
    uint32_t tamanio_stick = (uint32_t)atoi(identificador);
    if (tamanio_stick == 0) {
        log_error(logger, "Memory Stick con tamaño inválido: %s", identificador);
        return;
    }

    t_memory_stick_info* stick = malloc(sizeof(t_memory_stick_info));
    stick->fd      = client_fd;
    stick->tamanio = tamanio_stick;
    pthread_mutex_init(&stick->mutex_io, NULL);

    /* Puerto de escucha del stick (para que las CPUs se conecten directo). */
    stick->puerto[0] = '\0';
    const char* sep = strchr(identificador, ';');
    if (sep != NULL) {
        strncpy(stick->puerto, sep + 1, sizeof(stick->puerto) - 1);
        stick->puerto[sizeof(stick->puerto) - 1] = '\0';
    }

    /* IP del stick tomada de la conexión entrante (getpeername). */
    strcpy(stick->ip, "127.0.0.1");
    struct sockaddr_in peer;
    socklen_t peer_len = sizeof(peer);
    if (getpeername(client_fd, (struct sockaddr*)&peer, &peer_len) == 0) {
        inet_ntop(AF_INET, &peer.sin_addr, stick->ip, sizeof(stick->ip));
    }

    pthread_mutex_lock(&mutex_memoria);
    /* Base global = suma de todos los sticks existentes */
    uint32_t base = 0;
    for (int i = 0; i < list_size(lista_sticks); i++) {
        t_memory_stick_info* s = list_get(lista_sticks, i);
        base += s->tamanio;
    }
    stick->base_global = base;

    /* Agregar un hueco grande para todo el stick */
    t_hueco* h = malloc(sizeof(t_hueco));
    h->base    = base;
    h->tamanio = tamanio_stick;
    list_add(lista_huecos, h);

    list_add(lista_sticks, stick);
    pthread_mutex_unlock(&mutex_memoria);

    log_info(logger, "## Memory Stick de %u bytes registrada (base_global: %u)", tamanio_stick, base);

    /* Notificar a KS que hay nueva memoria */
    if (fd_kernel_scheduler >= 0) {
        pthread_mutex_lock(&mutex_ks_write);
        t_paquete* pkt = crear_paquete(NUEVA_MEMORIA_DISPONIBLE);
        agregar_int_a_paquete(pkt, (int)tamanio_stick);
        enviar_paquete(pkt, fd_kernel_scheduler);
        eliminar_paquete(pkt);
        pthread_mutex_unlock(&mutex_ks_write);
    }

    /* Mantener conexión abierta; detectar desconexión SIN consumir bytes del
       socket. Ese socket lo usan stick_leer_raw/stick_escribir_raw para las
       operaciones de I/O: si acá hiciéramos recv() competiríamos por los datos
       de sus respuestas y corromperíamos el stream. Con poll() y events=0 sólo
       esperamos POLLHUP/POLLERR (siempre reportados en revents), es decir el
       cierre de la conexión, sin tocar los datos. */
    struct pollfd pfd;
    pfd.fd = client_fd;
    pfd.events = 0;
    while (1) {
        pfd.revents = 0;
        int r = poll(&pfd, 1, -1);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) break;
    }

    /* Memory Stick desconectada = BSOD */
    log_error(logger, "Memory Stick desconectada - notificando BSOD a KS");
    if (fd_kernel_scheduler >= 0) {
        pthread_mutex_lock(&mutex_ks_write);
        t_paquete* pkt = crear_paquete(MEMORIA_CORRUPTA);
        enviar_paquete(pkt, fd_kernel_scheduler);
        eliminar_paquete(pkt);
        pthread_mutex_unlock(&mutex_ks_write);
    }

    /* Remover stick de la lista */
    pthread_mutex_lock(&mutex_memoria);
    list_remove_element(lista_sticks, stick);
    pthread_mutex_unlock(&mutex_memoria);
    pthread_mutex_destroy(&stick->mutex_io);
    free(stick);
}

/* ── Handler: SWAP ──────────────────────────────────────────────── */

static void atender_swap(int client_fd) {
    /* Primer mensaje: INFO_SWAP con el tamaño de bloque y la cantidad de bloques. */
    int cod = recibir_operacion(client_fd);
    if (cod != INFO_SWAP) {
        log_error(logger, "SWAP: se esperaba INFO_SWAP, llegó %d", cod);
        return;
    }
    t_list* campos = recibir_paquete(client_fd);
    if (!campos || list_size(campos) < 2) {
        if (campos) list_destroy_and_destroy_elements(campos, free);
        log_error(logger, "SWAP: INFO_SWAP incompleto");
        return;
    }
    swap_block_size   = *(uint32_t*)list_get(campos, 0);
    swap_cant_bloques = *(uint32_t*)list_get(campos, 1);
    list_destroy_and_destroy_elements(campos, free);

    pthread_mutex_lock(&mutex_swap);
    free(swap_bloques_libres);
    swap_bloques_libres = malloc(sizeof(bool) * swap_cant_bloques);
    for (uint32_t i = 0; i < swap_cant_bloques; i++) swap_bloques_libres[i] = true;
    fd_swap = client_fd;
    pthread_mutex_unlock(&mutex_swap);

    log_info(logger, "## SWAP Conectado - %u bloques de %u bytes", swap_cant_bloques, swap_block_size);

    /* Mantener viva la conexión. Las lecturas/escrituras de bloques las
       realizan otros hilos (atención del KS) sobre fd_swap bajo mutex_swap,
       por lo que este hilo NO debe leer del socket. */
    while (fd_swap == client_fd) pause();
}

/* ── Dispatcher de clientes ──────────────────────────────────────── */

void* atender_cliente(void* arg) {
    int client_fd = *(int*)arg;
    free(arg);

    t_tipo_modulo tipo;
    char identificador[64] = {0};

    if (recibir_handshake(client_fd, &tipo, identificador, sizeof(identificador)) == -1) {
        log_error(logger, "Error al recibir handshake");
        liberar_conexion(client_fd);
        return NULL;
    }

    switch (tipo) {
        case MODULO_KERNEL_SCHEDULER:
            atender_ks(client_fd);
            break;
        case MODULO_CPU:
            log_info(logger, "## CPU %s Conectada", identificador);
            atender_cpu(client_fd);
            break;
        case MODULO_MEMORY_STICK:
            log_info(logger, "## Memory Stick de %d bytes Conectada", atoi(identificador));
            atender_memory_stick(client_fd, identificador);
            break;
        case MODULO_SWAP:
            atender_swap(client_fd);
            break;
        default:
            log_warning(logger, "Módulo desconocido: %s", nombre_modulo(tipo));
            break;
    }

    liberar_conexion(client_fd);
    return NULL;
}

/* ── main ───────────────────────────────────────────────────────── */

int main(int argc, char* argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Uso: %s [Archivo Config]\n", argv[0]);
        return EXIT_FAILURE;
    }

    t_config* config = config_create(argv[1]);
    if (!config) { fprintf(stderr, "Error al leer config: %s\n", argv[1]); return EXIT_FAILURE; }
    config_global = config;

    logger = log_create("kernel_memory.log", "KERNEL_MEMORY", true,
                        log_level_from_string(config_get_string_value(config, "LOG_LEVEL")));
    if (!logger) { config_destroy(config); return EXIT_FAILURE; }

    lista_procesos = list_create();
    lista_sticks   = list_create();
    lista_huecos   = list_create();

    char* puerto = config_get_string_value(config, "PUERTO_ESCUCHA");
    int server_fd = iniciar_servidor(logger, puerto);
    if (server_fd == -1) {
        log_error(logger, "No se pudo iniciar el servidor");
        config_destroy(config); log_destroy(logger);
        return EXIT_FAILURE;
    }

    log_info(logger, "Kernel Memory listo - Escuchando en puerto %s", puerto);

    while (1) {
        int client_fd = esperar_cliente(logger, server_fd);
        if (client_fd == -1) continue;

        int* fd_ptr = malloc(sizeof(int));
        *fd_ptr = client_fd;

        pthread_t thread;
        if (pthread_create(&thread, NULL, atender_cliente, fd_ptr) != 0) {
            free(fd_ptr); liberar_conexion(client_fd);
            continue;
        }
        pthread_detach(thread);
    }

    config_destroy(config);
    log_destroy(logger);
    return EXIT_SUCCESS;
}
