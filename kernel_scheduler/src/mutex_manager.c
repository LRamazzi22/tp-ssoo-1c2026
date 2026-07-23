#include "mutex_manager.h"
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <commons/log.h>
#include <semaphore.h>
#include <planificador_largo_plazo.h>
#include <planificador_corto_plazo.h>
#include <planificador_mediano_plazo.h>
#include <utils/utils.h>
#include <utils/protocol.h>

extern t_log* logger;
extern char algoritmo[];
extern int colas_cmn;

static t_list* lista_mutex = NULL; // Lista global de mutex
static pthread_mutex_t lista_mutex_lock = PTHREAD_MUTEX_INITIALIZER; // Protege a lista_mutex

static uint32_t prioridad_herencia(t_pcb* pcb);
static void aplicar_prioridad(t_pcb* pcb, uint32_t nueva);
static void heredar_prioridad(t_pcb* pcb);

static int buscar_mutex_en_lista(const char* nombre) {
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
	if (buscar_mutex_en_lista(nombre) == -1) {
		t_mutex* mutex = malloc(sizeof(t_mutex));
		mutex->nombre = strdup(nombre); // Usamos strdup para reservar memoria para el nombre
		mutex->propietario = NULL;
		mutex->procesosEnEspera = list_create();
		pthread_mutex_init(&mutex->lock, NULL); // Inicializamos el mutex interno con atributos por defecto
		list_add(lista_mutex, mutex); // Agregamos el mutex a la lista de mutex
		log_info(logger, "mutex_create: creado mutex %s", nombre);
	} else {
		log_warning(logger, "mutex_create: mutex %s ya existe", nombre);
	}
	pthread_mutex_unlock(&lista_mutex_lock);
}

void mutex_lock(const char* nombre, t_pcb* requester) {
	if (nombre == NULL || requester == NULL) return;

	if (requester->mutexes_tomados == NULL) {
		requester->mutexes_tomados = list_create();
		log_warning(logger, "mutex_lock: pcb %u no tenia lista mutexes_tomados, se inicializo.", requester->pid);
	}

	pthread_mutex_lock(&lista_mutex_lock);
	if (lista_mutex == NULL) lista_mutex = list_create();
	int idx = buscar_mutex_en_lista(nombre);
	if (idx == -1) {
		log_warning(logger, "mutex_lock: mutex %s no existe (use mutex_create primero)", nombre);
		pthread_mutex_unlock(&lista_mutex_lock);
		return;
	}
	t_mutex* mutex = list_get(lista_mutex, idx);

	pthread_mutex_lock(&mutex->lock);
	pthread_mutex_unlock(&lista_mutex_lock);

	t_pcb* prop_a_heredar = NULL;

	if (mutex->propietario == NULL) {
		mutex->propietario = requester;
		list_add(requester->mutexes_tomados, strdup(nombre)); // Agregamos el mutex a la lista de mutexes tomados por el proceso
		log_info(logger, "## (%u) Toma el Mutex %s", requester->pid, nombre);
	} else {
		t_pcb* prop = mutex->propietario;
		if (prop != NULL && requester->prioridad_actual < prop->prioridad_actual) {
			prop_a_heredar = prop;
		}

		list_add(mutex->procesosEnEspera, requester);
		log_info(logger, "## (%u) - Solicitó syscall: MUTEX_LOCK (encolado en %s)", requester->pid, nombre);
		pcb_cambiar_estado(requester, BLOCK);
		mediano_plazo_al_bloquear(requester);
	}
	pthread_mutex_unlock(&mutex->lock);

	if (prop_a_heredar != NULL) {
		aplicar_prioridad(prop_a_heredar, requester->prioridad_actual);
		heredar_prioridad(prop_a_heredar);
	}
}

void mutex_unlock(const char* nombre, t_pcb* requester) {
	if (nombre == NULL || requester == NULL) return;

	pthread_mutex_lock(&lista_mutex_lock);
	int idx = buscar_mutex_en_lista(nombre);
	if (idx == -1) {
		log_warning(logger, "mutex_unlock: mutex %s no existe", nombre);
		pthread_mutex_unlock(&lista_mutex_lock);
		return;
	}
	t_mutex* mutex = list_get(lista_mutex, idx);

	pthread_mutex_lock(&mutex->lock);
	if (mutex->propietario != requester) {
		log_warning(logger, "Intento de unlock inválido: PID %u no es propietario de %s", requester->pid, nombre);
		pthread_mutex_unlock(&mutex->lock);
		pthread_mutex_unlock(&lista_mutex_lock);
		return;
	}

	if (requester->mutexes_tomados != NULL) {
		for (int i = 0; i < list_size(requester->mutexes_tomados); i++) {
			char* s = list_get(requester->mutexes_tomados, i);
			if (s && strcmp(s, nombre) == 0) {
				char* removed = list_remove(requester->mutexes_tomados, i);
				free(removed);
				break;
			}
		}
	} else {
		log_warning(logger, "mutex_unlock: pcb %u no tenia lista mutexes_tomados al liberar %s", requester->pid, nombre);
	}
	
	log_info(logger, "## (%u) Libera el Mutex %s", requester->pid, nombre);
	
	t_pcb* ant_prop = requester; // Guardamos el anterior propietario para recalcular su prioridad

	if (mutex->procesosEnEspera != NULL && !list_is_empty(mutex->procesosEnEspera)) {
		t_pcb* siguiente = list_remove(mutex->procesosEnEspera, 0); // Sacamos al siguiente proceso de la lista de espera
		mutex->propietario = siguiente; // Le asignamos el mutex al siguiente proceso
		list_add(siguiente->mutexes_tomados, strdup(nombre)); 
		pthread_mutex_unlock(&mutex->lock);
		pthread_mutex_unlock(&lista_mutex_lock);

		log_info(logger, "## (%u) Toma el Mutex %s", siguiente->pid, nombre);
		/* Si se suspendió mientras esperaba el mutex, pasa a SUSP.READY;
		   si no, vuelve a READY. */
		if (!mediano_plazo_fin_bloqueo(siguiente)) {
			encolar_ready(siguiente);
		}
	} else {
		/* El log de "Libera el Mutex" ya se emitió más arriba, para las dos ramas. */
		mutex->propietario = NULL;
		pthread_mutex_unlock(&mutex->lock);
		pthread_mutex_unlock(&lista_mutex_lock);
	}
	
	if (ant_prop != NULL) {
		uint32_t nueva = prioridad_herencia(ant_prop);
		aplicar_prioridad(ant_prop, nueva);
	}
}

void mutex_destroy(const char* nombre) {
	if (nombre == NULL) return;
	pthread_mutex_lock(&lista_mutex_lock);
	if (lista_mutex == NULL) {
		pthread_mutex_unlock(&lista_mutex_lock);
		return;
	}

	int idx = buscar_mutex_en_lista(nombre);
	if (idx != -1) {
		t_mutex* mutex = list_get(lista_mutex, idx);
		pthread_mutex_lock(&mutex->lock);
		if (mutex->procesosEnEspera != NULL && !list_is_empty(mutex->procesosEnEspera)) {
			log_error(logger, "mutex_destroy: intento de destruir mutex %s con procesos en espera (%d). Operación abortada.", nombre, list_size(mutex->procesosEnEspera));
			pthread_mutex_unlock(&mutex->lock);
			pthread_mutex_unlock(&lista_mutex_lock);
			return;
		}
		if (mutex->propietario != NULL) {
			log_warning(logger, "mutex_destroy: destruyendo mutex %s que todavia tiene propietario PID %u", nombre, mutex->propietario->pid);
		}

		list_remove(lista_mutex, idx);
		free(mutex->nombre);
		if (mutex->procesosEnEspera != NULL) list_destroy(mutex->procesosEnEspera);
		pthread_mutex_unlock(&mutex->lock);
		pthread_mutex_destroy(&mutex->lock);
		free(mutex);
	}

	pthread_mutex_unlock(&lista_mutex_lock);
}

static void heredar_prioridad(t_pcb* pcb) {
	if (pcb == NULL) return;
	pthread_mutex_lock(&lista_mutex_lock);
	if (lista_mutex == NULL) {
		pthread_mutex_unlock(&lista_mutex_lock);
		return;
	}

	for (int i = 0; i < list_size(lista_mutex); i++) {
		t_mutex* m = (t_mutex*)list_get(lista_mutex, i);
		pthread_mutex_lock(&m->lock);
		bool found = false;
		for (int j = 0; j < list_size(m->procesosEnEspera); j++) {
			t_pcb* waiter = (t_pcb*)list_get(m->procesosEnEspera, j);
			if (waiter == pcb) { found = true; break; }
		}
		if (found) {
			t_pcb* prop = m->propietario;
			if (prop != NULL && prop != pcb) {
				if (pcb->prioridad_actual < prop->prioridad_actual) {
					aplicar_prioridad(prop, pcb->prioridad_actual);
				notificar_cambio_prioridad(prop);
					pthread_mutex_unlock(&m->lock);
					pthread_mutex_unlock(&lista_mutex_lock);
					heredar_prioridad(prop);
					pthread_mutex_lock(&lista_mutex_lock);
					i = -1; // se incrementa a 0 al final del for
				} else {
					pthread_mutex_unlock(&m->lock);
				}
			} else {
				pthread_mutex_unlock(&m->lock);
			}
		} else {
			pthread_mutex_unlock(&m->lock);
		}
	}

	pthread_mutex_unlock(&lista_mutex_lock);
}

static uint32_t prioridad_herencia(t_pcb* pcb) {
	if (pcb == NULL) return 0;
	// Empezamos con la prioridad original del proceso (menor numero = mayor prioridad)
	uint32_t mejor_prioridad = pcb->prioridad;
	pthread_mutex_lock(&lista_mutex_lock);
	if (lista_mutex != NULL && pcb->mutexes_tomados != NULL) {
		for (int i = 0; i < list_size(pcb->mutexes_tomados); i++) {
			char* nombre = list_get(pcb->mutexes_tomados, i);
			int idx = buscar_mutex_en_lista(nombre);
			if (idx != -1) {
				t_mutex* mutex = list_get(lista_mutex, idx);
				pthread_mutex_lock(&mutex->lock);
				if (mutex->procesosEnEspera != NULL) {
					for (int j = 0; j < list_size(mutex->procesosEnEspera); j++) {
						t_pcb* procesoEsperando = list_get(mutex->procesosEnEspera, j);
						if (procesoEsperando && procesoEsperando->prioridad_actual < mejor_prioridad) {
							mejor_prioridad = procesoEsperando->prioridad_actual;
						}
					}
				}
				pthread_mutex_unlock(&mutex->lock);
			}
		}
	}
	pthread_mutex_unlock(&lista_mutex_lock);
	if (strcmp(algoritmo, "CMN") == 0 && colas_cmn > 0 && mejor_prioridad >= (uint32_t)colas_cmn)
		mejor_prioridad = (uint32_t)(colas_cmn - 1);
	return mejor_prioridad;
}

static void aplicar_prioridad(t_pcb* pcb, uint32_t nueva) {
	if (pcb == NULL) return;
	pcb_cambiar_prioridad(pcb, nueva);
}