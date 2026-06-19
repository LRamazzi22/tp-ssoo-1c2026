#include "mutex_manager.h"
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <commons/log.h>
#include <semaphore.h>
#include <planificador_largo_plazo.h>
#include <utils/utils.h>
#include <utils/protocol.h>

extern t_log* logger;
extern t_list* cola_ready; // Lista que contiene los PCBs en estado READY
extern pthread_mutex_t mutex_ready; // Mutex para proteger el acceso a la cola_ready
extern sem_t sem_ready; // Semáforo que indica la cantidad de PCBs en READY
extern t_pcb* pcb_en_ejecucion;
extern int cpu_socket_global; // Socket del CPU para enviar interrupciones de desalojo por herencia de prioridades
extern char algoritmo[];

static t_list* lista_mutex = NULL; // Lista global de mutex
static pthread_mutex_t lista_mutex_lock = PTHREAD_MUTEX_INITIALIZER; // Protege a lista_mutex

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

static uint32_t calcular_prioridad_heredada(t_pcb* pcb) { // Deuelve el valor numérico del proceso con mayor prioridad
	if (pcb == NULL) return 0;
	uint32_t maxPrioridad = pcb->prioridad;
	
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
						if (procesoEsperando && procesoEsperando->prioridad_actual > maxPrioridad) {
							maxPrioridad = procesoEsperando->prioridad_actual;
						}
					}
				}
				pthread_mutex_unlock(&mutex->lock);
			}
		}
	}
	pthread_mutex_unlock(&lista_mutex_lock);
	return maxPrioridad;
}

static void aplicar_prioridad(t_pcb* pcb, uint32_t nueva) {
	if (pcb == NULL) return;
	pcb_cambiar_prioridad(pcb, nueva);
}

static void reposicionar_ready_por_prioridad(t_pcb* pcb) {
	if (pcb == NULL || pcb->estado != READY) return;

	pthread_mutex_lock(&mutex_ready);
	bool encontrado = false;
	for (int i = 0; i < list_size(cola_ready); i++) {
		t_pcb* item = list_get(cola_ready, i);
		if (item == pcb) {
			list_remove(cola_ready, i);
			encontrado = true;
			list_add_in_index(cola_ready, 0, pcb);
			break;
		}
	}
	pthread_mutex_unlock(&mutex_ready);

	if (strcmp(algoritmo, "CMN") == 0) {
		if (pcb_en_ejecucion != NULL && ((pcb->prioridad_actual) > (pcb_en_ejecucion->prioridad_actual))) {
			if (cpu_socket_global != -1) {
				t_paquete* paquete_interrupcion = crear_paquete(INTERRUPCION_QUANTUM);
				agregar_int_a_paquete(paquete_interrupcion, pcb_en_ejecucion->pid);
				enviar_paquete(paquete_interrupcion, cpu_socket_global);
				eliminar_paquete(paquete_interrupcion);
				log_info(logger, "Interrupción de desalojo enviada al PID %u por prioridad heredada del PID %u", pcb_en_ejecucion->pid, pcb->pid);
			}
		}
	}
}

static void propagar_prioridad_arriba(t_pcb* pcb) {
	if (pcb == NULL) return;
	// Recorremos todos los mutex para encontrar si pcb está en alguna cola de espera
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
			t_pcb* owner = m->propietario;
			if (owner != NULL && owner != pcb) {
				if (pcb->prioridad_actual > owner->prioridad_actual) {
					aplicar_prioridad(owner, pcb->prioridad_actual);
					reposicionar_ready_por_prioridad(owner);
					pthread_mutex_unlock(&m->lock);
					pthread_mutex_unlock(&lista_mutex_lock);
					propagar_prioridad_arriba(owner);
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

	if (mutex->propietario == NULL) {
		mutex->propietario = requester;
		list_add(requester->mutexes_tomados, strdup(nombre)); // Agregamos el mutex a la lista de mutexes tomados por el proceso
		log_info(logger, "## (%u) Toma el Mutex %s", requester->pid, nombre);
	} else {
		// Si hubiera algún proceso en el mutex, aplicamos herencia de prioridad si corresponde,
		// luego agregamos al requester a la lista de espera y lo bloqueamos.
		t_pcb* owner = mutex->propietario;
		if (owner != NULL && requester->prioridad_actual > owner->prioridad_actual) {
			aplicar_prioridad(owner, requester->prioridad_actual);
			propagar_prioridad_arriba(owner);
		}

		list_add(mutex->procesosEnEspera, requester);
		log_info(logger, "## (%u) - Solicitó syscall: MUTEX_LOCK (encolado en %s)", requester->pid, nombre);
		pcb_cambiar_estado(requester, BLOCK);
	}
	pthread_mutex_unlock(&mutex->lock);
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

	// Eliminamos el mutex de la lista de mutexes tomados por el proceso requester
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

	// Guardamos el propietario antiguo para recalcular su prioridad
	t_pcb* old_owner = requester;

	if (mutex->procesosEnEspera != NULL && !list_is_empty(mutex->procesosEnEspera)) {
		t_pcb* siguiente = list_remove(mutex->procesosEnEspera, 0); // Sacamos al siguiente proceso de la lista de espera
		mutex->propietario = siguiente; // Le asignamos el mutex al siguiente proceso
		list_add(siguiente->mutexes_tomados, strdup(nombre)); 
		pthread_mutex_unlock(&mutex->lock);
		pthread_mutex_unlock(&lista_mutex_lock);

		log_info(logger, "## (%u) Toma el Mutex %s", siguiente->pid, nombre);
		pcb_cambiar_estado(siguiente, READY);
		encolar_ready(siguiente);
	} else {
		mutex->propietario = NULL;
		log_info(logger, "## (%u) Libera el Mutex %s", requester->pid, nombre);
		pthread_mutex_unlock(&mutex->lock);
		pthread_mutex_unlock(&lista_mutex_lock);
	}
	
	if (old_owner != NULL) {
		uint32_t nueva = calcular_prioridad_heredada(old_owner);
		aplicar_prioridad(old_owner, nueva);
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