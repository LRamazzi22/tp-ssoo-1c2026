#ifndef MUTEX_MANAGER_H
#define MUTEX_MANAGER_H

#include <stdint.h>
#include <pthread.h>
#include <commons/collections/list.h>
#include <utils/utils.h>

typedef struct {
    char* nombre;
    uint32_t procesoEnMutex; // PID del proceso que tiene el mutex
    t_list* procesosEnEspera;
    pthread_mutex_t lock;
} t_mutex;

void mutex_create(const char* nombre);
void mutex_lock(const char* nombre, t_pcb* requester);
void mutex_unlock(const char* nombre, t_pcb* requester);
void mutex_destroy(const char* nombre);

#endif
