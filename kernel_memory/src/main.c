#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>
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
    pthread_mutex_t mutex_io;
} t_memory_stick_info;

typedef struct {
    uint32_t pid;
    char** instrucciones;
    int num_instrucciones;
    t_registros_cpu contexto;
    t_list* tabla_segmentos;    /* t_segmento* */
} t_proceso;

/* ── Globales ────────────────────────────────────────────────────── */

t_list* lista_procesos  = NULL;
t_list* lista_sticks    = NULL;   /* t_memory_stick_info* */
t_list* lista_huecos    = NULL;   /* t_hueco* */
int fd_kernel_scheduler = -1;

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

/* Public stick read: acquires mutex and routes by physical address */
static int leer_de_stick(uint32_t dir_fisica, uint32_t tamanio, void* out) {
    pthread_mutex_lock(&mutex_memoria);
    t_memory_stick_info* stick = buscar_stick(dir_fisica);
    if (!stick) {
        pthread_mutex_unlock(&mutex_memoria);
        log_error(logger, "LEER: sin stick para dir_fisica %u", dir_fisica);
        return -1;
    }
    uint32_t dir_local = dir_fisica - stick->base_global;
    pthread_mutex_lock(&stick->mutex_io);
    pthread_mutex_unlock(&mutex_memoria);
    int r = stick_leer_raw(stick, dir_local, tamanio, out);
    pthread_mutex_unlock(&stick->mutex_io);
    return r;
}

/* Public stick write */
static int escribir_en_stick(uint32_t dir_fisica, uint32_t tamanio, const void* datos) {
    pthread_mutex_lock(&mutex_memoria);
    t_memory_stick_info* stick = buscar_stick(dir_fisica);
    if (!stick) {
        pthread_mutex_unlock(&mutex_memoria);
        log_error(logger, "ESCRIBIR: sin stick para dir_fisica %u", dir_fisica);
        return -1;
    }
    uint32_t dir_local = dir_fisica - stick->base_global;
    pthread_mutex_lock(&stick->mutex_io);
    pthread_mutex_unlock(&mutex_memoria);
    int r = stick_escribir_raw(stick, dir_local, tamanio, datos);
    pthread_mutex_unlock(&stick->mutex_io);
    return r;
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
                leer_de_stick(seg->base, seg->limite, tmp);
                escribir_en_stick(nueva_base, seg->limite, tmp);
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
        case LEER_MEMORIA: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, client_fd);
            if (!buf) break;
            int desp = 0;
            
            int t0; memcpy(&t0, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t pid; memcpy(&pid, buf+desp, t0); desp += t0;
            
            int t1; memcpy(&t1, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t dir_fisica; memcpy(&dir_fisica, buf+desp, t1); desp += t1;
            
            int t2; memcpy(&t2, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t tamanio; memcpy(&tamanio, buf+desp, t2);
            free(buf);

            log_info(logger, "## PID: %u - Leer Memoria (CPU) - Dir. Física: %u - Tamaño: %u", pid, dir_fisica, tamanio);

            void* datos = malloc(tamanio);
            memset(datos, 0, tamanio);
            leer_de_stick(dir_fisica, tamanio, datos);

            // Le respondemos directo a la CPU con los bytes crudos (sin magia)
            t_paquete* resp = crear_paquete(LEER_MEMORIA); 
            agregar_a_paquete(resp, datos, tamanio);
            enviar_paquete(resp, client_fd);
            
            eliminar_paquete(resp);
            free(datos);
            break;
        }

        case ESCRIBIR_MEMORIA: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, client_fd);
            if (!buf) break;
            int desp = 0;
            
            int t0; memcpy(&t0, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t pid; memcpy(&pid, buf+desp, t0); desp += t0;
            
            int t1; memcpy(&t1, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t dir_fisica; memcpy(&dir_fisica, buf+desp, t1); desp += t1;
            
            int t2; memcpy(&t2, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t tamanio; memcpy(&tamanio, buf+desp, t2); desp += t2;
            
            int t3; memcpy(&t3, buf+desp, sizeof(int)); desp += sizeof(int);
            void* datos = buf + desp;

            log_info(logger, "## PID: %u - Escribir Memoria (CPU) - Dir. Física: %u - Tamaño: %u", pid, dir_fisica, tamanio);
            escribir_en_stick(dir_fisica, tamanio, datos);
            free(buf);

            // Le avisamos a la CPU que ya escribimos para que siga ejecutando
            t_paquete* resp = crear_paquete(IO_FINALIZADA); // O el enum de confirmación que espere tu CPU
            enviar_paquete(resp, client_fd);
            eliminar_paquete(resp);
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
    log_info(logger, "## Kernel Scheduler Conectado");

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

                log_info(logger, "## PID: %u - Segmento %u asignado (base: %u, limite: %u)", pid, seg_id, base, tamanio);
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
                /* Liberar todos los segmentos */
                while (!list_is_empty(proc->tabla_segmentos)) {
                    t_segmento* seg = list_remove(proc->tabla_segmentos, 0);
                    pthread_mutex_lock(&mutex_memoria);
                    liberar_hueco(seg->base, seg->limite);
                    pthread_mutex_unlock(&mutex_memoria);
                    free(seg);
                }
                list_destroy(proc->tabla_segmentos);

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
        case LEER_MEMORIA: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, client_fd);
            if (!buf) break;
            int desp = 0;
            
            int t0; memcpy(&t0, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t pid; memcpy(&pid, buf+desp, t0); desp += t0;
            
            int t1; memcpy(&t1, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t dir_fisica; memcpy(&dir_fisica, buf+desp, t1); desp += t1;
            
            int t2; memcpy(&t2, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t tamanio; memcpy(&tamanio, buf+desp, t2);
            free(buf);

            log_info(logger, "## PID: %u - Leer Memoria - Dir. Física: %u - Tamaño: %u", pid, dir_fisica, tamanio);

            void* datos = malloc(tamanio);
            memset(datos, 0, tamanio);
            leer_de_stick(dir_fisica, tamanio, datos);

            // --- INICIO DE LA MAGIA SALVADORA ---
            // 1. Creamos un buffer 1 byte más grande y le clavamos el terminador nulo '\0'
            char* texto_seguro = malloc(tamanio + 1);
            memcpy(texto_seguro, datos, tamanio);
            texto_seguro[tamanio] = '\0';

            // 2. Armamos la respuesta (OJO: usá el enum que tengas en protocol.h, ej: RESPUESTA_LECTURA_MEMORIA)
            t_paquete* resp = crear_paquete(RESPUESTA_LECTURA_MEMORIA); 
            
            // 3. Mandamos PRIMERO el PID, y SEGUNDO el texto seguro (con tamaño + 1)
            agregar_a_paquete(resp, &pid, sizeof(uint32_t));
            agregar_a_paquete(resp, texto_seguro, tamanio + 1); 
            
            // 4. Enviamos la respuesta al Kernel Scheduler
            // (Si usás un mutex para escribirle al KS como 'mutex_ks_write', descomentalo)
            // pthread_mutex_lock(&mutex_ks_write);
            enviar_paquete(resp, client_fd);
            // pthread_mutex_unlock(&mutex_ks_write);
            
            eliminar_paquete(resp);
            free(texto_seguro);
            free(datos);
            // --- FIN DE LA MAGIA ---
            break;
        }

        case ESCRIBIR_MEMORIA: {
            int tam = 0;
            void* buf = recibir_buffer(&tam, client_fd);
            if (!buf) break;
            int desp = 0;
            int t0; memcpy(&t0, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t pid; memcpy(&pid, buf+desp, t0); desp += t0;
            int t1; memcpy(&t1, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t dir_fisica; memcpy(&dir_fisica, buf+desp, t1); desp += t1;
            int t2; memcpy(&t2, buf+desp, sizeof(int)); desp += sizeof(int);
            uint32_t tamanio; memcpy(&tamanio, buf+desp, t2); desp += t2;
            int t3; memcpy(&t3, buf+desp, sizeof(int)); desp += sizeof(int);
            void* datos = buf + desp;

            log_info(logger, "## PID: %u - Escribir Memoria - Dir. Física: %u - Tamaño: %u", pid, dir_fisica, tamanio);
            escribir_en_stick(dir_fisica, tamanio, datos);
            free(buf);

            pthread_mutex_lock(&mutex_ks_write);
            // Usá un enum nuevo que tengas en tu protocolo, ej: ESCRITURA_OK
            t_paquete* resp = crear_paquete(ESCRITURA_OK); 
            agregar_a_paquete(resp, &pid, sizeof(uint32_t)); // ¡Clave devolver el PID!
            enviar_paquete(resp, client_fd);
            eliminar_paquete(resp);
            pthread_mutex_unlock(&mutex_ks_write);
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
    uint32_t tamanio_stick = (uint32_t)atoi(identificador);
    if (tamanio_stick == 0) {
        log_error(logger, "Memory Stick con tamaño inválido: %s", identificador);
        return;
    }

    t_memory_stick_info* stick = malloc(sizeof(t_memory_stick_info));
    stick->fd      = client_fd;
    stick->tamanio = tamanio_stick;
    pthread_mutex_init(&stick->mutex_io, NULL);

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

    /* Mantener conexión abierta; detectar desconexión */
    char buf;
    while (recv(client_fd, &buf, 1, 0) > 0);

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
            log_info(logger, "## Memory Stick de %s bytes Conectada", identificador);
            atender_memory_stick(client_fd, identificador);
            break;
        case MODULO_SWAP:
            log_info(logger, "## SWAP Conectado");
            { char b; while (recv(client_fd, &b, 1, 0) > 0); }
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
