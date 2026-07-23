#include <gestor_procesos.h>
#include <stdlib.h>
#include <stdio.h>
#include <pthread.h>
#include <commons/collections/dictionary.h>
#include <utils/utils.h>

// Diccionario global pid -> t_pcb*. Sirve para encontrar el pcb desde cualquier hilo
static t_dictionary* tabla_procesos = NULL;
static t_list* lista_todos = NULL;
static pthread_mutex_t mutex_tabla = PTHREAD_MUTEX_INITIALIZER;

static uint32_t contador_pid = 0;
static pthread_mutex_t mutex_pid = PTHREAD_MUTEX_INITIALIZER;

void gestor_procesos_inicializar(void) {
    pthread_mutex_lock(&mutex_tabla);
    if (tabla_procesos == NULL) {
        tabla_procesos = dictionary_create();
    }
    if (lista_todos == NULL) {
        lista_todos = list_create();
    }
    pthread_mutex_unlock(&mutex_tabla);
}

uint32_t gestor_procesos_proximo_pid(void) {
    pthread_mutex_lock(&mutex_pid);
    uint32_t pid = contador_pid++;
    pthread_mutex_unlock(&mutex_pid);
    return pid;
}

static char* clave_de_pid(uint32_t pid) {
    char* clave = malloc(16);
    snprintf(clave, 16, "%u", pid);
    return clave;
}

void gestor_procesos_registrar(t_pcb* pcb) {
    if (pcb == NULL) return;

    char* clave = clave_de_pid(pcb->pid);
    pthread_mutex_lock(&mutex_tabla);
    if (tabla_procesos == NULL) {
        tabla_procesos = dictionary_create();
    }
    if (lista_todos == NULL) {
        lista_todos = list_create();
    }
    dictionary_put(tabla_procesos, clave, pcb);
    list_add(lista_todos, pcb);
    pthread_mutex_unlock(&mutex_tabla);
    free(clave);
}

t_pcb* buscar_pcb_por_pid(uint32_t pid) {
    char* clave = clave_de_pid(pid);
    pthread_mutex_lock(&mutex_tabla);
    t_pcb* pcb = NULL;
    if (tabla_procesos != NULL) {
        pcb = dictionary_get(tabla_procesos, clave);
    }
    pthread_mutex_unlock(&mutex_tabla);
    free(clave);
    return pcb;
}

t_list* gestor_procesos_listar(void) {
    t_list* todos = list_create();

    pthread_mutex_lock(&mutex_tabla);
    if (lista_todos != NULL) {
        for (int i = 0; i < list_size(lista_todos); i++)
            list_add(todos, list_get(lista_todos, i));
    }
    pthread_mutex_unlock(&mutex_tabla);

    return todos;
}

void gestor_procesos_eliminar(uint32_t pid) {
    char* clave = clave_de_pid(pid);
    pthread_mutex_lock(&mutex_tabla);
    t_pcb* pcb = NULL;
    if (tabla_procesos != NULL) {
        pcb = dictionary_get(tabla_procesos, clave);
        dictionary_remove(tabla_procesos, clave);
    }
    if (lista_todos != NULL && pcb != NULL) {
        list_remove_element(lista_todos, pcb);
    }
    pthread_mutex_unlock(&mutex_tabla);
    free(clave);
}
