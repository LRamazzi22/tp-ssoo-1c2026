#include "mutex_manager.h"
#include <stdlib.h>
#include <string.h>
#include <commons/log.h>
#include <semaphore.h>

extern t_log* logger;
extern t_list* cola_ready; // Lista que contiene los PCBs en estado READY
extern pthread_mutex_t mutex_ready; // Mutex para proteger el acceso a la cola_ready
extern sem_t sem_ready; // Semáforo que indica la cantidad de PCBs en READY

static t_list* lista_mutex = NULL; // Lista global de mutex
static pthread_mutex_t lista_mutex_lock = PTHREAD_MUTEX_INITIALIZER; // Protege a lista_mutex

static int buscar_mutex(const char* nombre) {
	if (lista_mutex != NULL) {
		for (int i = 0; i < list_size(lista_mutex); i++) {
			t_mutex* mutex = list_get(lista_mutex, i);
			if (strcmp(mutex->nombre, nombre) == 0) {
				return i;
			}
		}
	}
	return -1;
}

void mutex_create(const char* nombre) {
	if (nombre == NULL) return;

	pthread_mutex_lock(&lista_mutex_lock);
	if (lista_mutex == NULL) lista_mutex = list_create();
	if (buscar_mutex(nombre) == -1) {
		t_mutex* mutex = malloc(sizeof(t_mutex));
		mutex->nombre = strdup(nombre); // Usamos strdup para reservar memoria para el nombre
		mutex->procesoEnMutex = 0;
		mutex->procesosEnEspera = list_create();
		pthread_mutex_init(&mutex->lock, NULL); // Inicializamos el mutex interno con atributos por defecto
		list_add(lista_mutex, mutex); // Agregamos el mutex a la lista de mutex
	}
	pthread_mutex_unlock(&lista_mutex_lock);
}

void mutex_lock(const char* nombre, t_pcb* requester) {
	if (nombre == NULL || requester == NULL) return;

	pthread_mutex_lock(&lista_mutex_lock);
	if (lista_mutex == NULL) lista_mutex = list_create();
	int idx = buscar_mutex(nombre);
	if (idx == -1) {
		log_warning(logger, "mutex_lock: mutex %s no existe (use mutex_create primero)", nombre);
		pthread_mutex_unlock(&lista_mutex_lock);
		return;
	}
	t_mutex* mutex = list_get(lista_mutex, idx);

	pthread_mutex_lock(&mutex->lock);
	pthread_mutex_unlock(&lista_mutex_lock); // Liberamos para minimizar la sección critica ya que ya no necesitamos acceder a la lista de mutex

	// Si no hay ningún proceso con el mutex, se lo asignamos al requester
	if (mutex->procesoEnMutex == 0) {
		mutex->procesoEnMutex = requester->pid;
		list_add(requester->mutexes_tomados, strdup(nombre)); // Agregamos el mutex a la lista de mutexes tomados por el proceso
		log_info(logger, "## (%u) Toma el Mutex %s", requester->pid, nombre);
	} else {
		// Si hubiera algún proceso en el mutex, agregamos al requester a la lista de espera y lo bloqueamos
		list_add(mutex->procesosEnEspera, requester);
		log_info(logger, "## (%u) - Solicitó syscall: MUTEX_LOCK", requester->pid);
		pcb_cambiar_estado(requester, BLOCK);
	}
	pthread_mutex_unlock(&mutex->lock);
}

void mutex_unlock(const char* nombre, t_pcb* requester) {
	if (nombre == NULL || requester == NULL) return;

	pthread_mutex_lock(&lista_mutex_lock);
	int idx = buscar_mutex(nombre);
	if (idx == -1) {
		log_warning(logger, "mutex_unlock: mutex %s no existe", nombre);
		pthread_mutex_unlock(&lista_mutex_lock);
		return;
	}
	t_mutex* mutex = list_get(lista_mutex, idx);

	pthread_mutex_lock(&mutex->lock);
	if (mutex->procesoEnMutex != requester->pid) {
		log_warning(logger, "Intento de unlock inválido: PID %u no es propietario de %s", requester->pid, nombre);
		pthread_mutex_unlock(&mutex->lock);
		pthread_mutex_unlock(&lista_mutex_lock);
		return;
	}

	// Eliminamos el mutex de la lista de mutexes tomados por el proceso requester
	for (int i = 0; i < list_size(requester->mutexes_tomados); i++) {
		char* s = list_get(requester->mutexes_tomados, i);
		if (s && strcmp(s, nombre) == 0) {
			char* removed = list_remove(requester->mutexes_tomados, i);
			free(removed);
			break;
		}
	}

	if (!list_is_empty(mutex->procesosEnEspera)) {
		t_pcb* next = (t_pcb*)list_remove(mutex->procesosEnEspera, 0);
		mutex->procesoEnMutex = next->pid;
		list_add(next->mutexes_tomados, strdup(nombre));
		pthread_mutex_unlock(&mutex->lock);
		pthread_mutex_unlock(&lista_mutex_lock);

		log_info(logger, "## (%u) Toma el Mutex %s", next->pid, nombre);
		pcb_cambiar_estado(next, READY);
		pthread_mutex_lock(&mutex_ready);
		list_add(cola_ready, next);
		sem_post(&sem_ready);
		pthread_mutex_unlock(&mutex_ready);
	} else {
		mutex->procesoEnMutex = 0;
		log_info(logger, "## (%u) Libera el Mutex %s", requester->pid, nombre);
		pthread_mutex_unlock(&mutex->lock);
		pthread_mutex_unlock(&lista_mutex_lock);
	}
}

void mutex_destroy(const char* nombre) {
	if (nombre == NULL) return;
	pthread_mutex_lock(&lista_mutex_lock);
	if (lista_mutex == NULL) {
		pthread_mutex_unlock(&lista_mutex_lock);
		return;
	}

	int idx = buscar_mutex(nombre);
	if (idx >= 0) {
		t_mutex* mutex = list_get(lista_mutex, idx);
		pthread_mutex_lock(&mutex->lock);
		list_remove(lista_mutex, idx);
		free(mutex->nombre);
		list_destroy(mutex->procesosEnEspera);
		pthread_mutex_unlock(&mutex->lock);
		pthread_mutex_destroy(&mutex->lock);
		free(mutex);
	}

	pthread_mutex_unlock(&lista_mutex_lock);
}