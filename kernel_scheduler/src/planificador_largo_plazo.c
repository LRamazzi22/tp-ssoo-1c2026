#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>

#include <commons/collections/list.h>
#include <commons/log.h>

#include <planificador_largo_plazo.h>
#include <utils/utils.h>

/* Logger y descriptor del socket con Kernel Memory (definidos en main.c) */
extern t_log* logger;
extern int fd_kernel_memory;

/* Colas de procesos: NEW y READY */
static t_list* cola_new;   // lista de t_pcb* en estado NEW
t_list* cola_ready; // lista de t_pcb* en estado READY

/* Sincronización para acceso concurrente a las colas */
static pthread_mutex_t mutex_new = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_ready = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t cond_ready = PTHREAD_COND_INITIALIZER; // notifica al planificador corto plazo

/* Sincronización para BSOD (corrupción de memoria) */
static pthread_mutex_t mutex_bsod = PTHREAD_MUTEX_INITIALIZER;
static bool bsod_flag = false;

void iniciar_planificacion_largo_plazo(){
    cola_new = list_create();
	cola_ready = list_create();

	pthread_t hilo_new_to_ready;
	pthread_create(&hilo_new_to_ready, NULL, planificador_new_to_ready, NULL);
	pthread_detach(hilo_new_to_ready);

    pthread_t hilo_km;
	pthread_create(&hilo_km, NULL, planificador_kernel_memory_listener, NULL);
    pthread_detach(hilo_km);
}

void* planificador_new_to_ready(void* _unused){
	(void)_unused;
	pthread_mutex_lock(&mutex_bsod);
	bool bsod = bsod_flag;
	pthread_mutex_unlock(&mutex_bsod);
	while (!bsod){
		pthread_mutex_lock(&mutex_new);
		while (!list_is_empty(cola_new)){
			t_pcb* pcb = list_remove(cola_new, 0);
			if (pcb){
				pthread_mutex_lock(&mutex_ready);
				list_add(cola_ready, pcb);
				pthread_mutex_unlock(&mutex_ready);
				/* Actualizar estado (genera el log obligatorio) y avisar al planificador corto */
				pcb_cambiar_estado(pcb, READY);
				pthread_cond_signal(&cond_ready);
			}
		}
		pthread_mutex_unlock(&mutex_new);
		pthread_cond_broadcast(&cond_ready);
		sleep(1);
		pthread_mutex_lock(&mutex_bsod);
		bsod = bsod_flag;
		pthread_mutex_unlock(&mutex_bsod);
	}
	return NULL;
}

static void finalizar_proceso(t_pcb* pcb, const char* motivo){
	if (!pcb) return;
	/* Cambiar estado a EXIT_PROCESS (genera log obligatorio) y destruir PCB correctamente */
	pcb_cambiar_estado(pcb, EXIT_PROCESS);
	log_info(logger, "## (%u) finalizó su ejecución con motivo de %s", pcb->pid, motivo);
	pcb_destruir(pcb);
}

/*
 * finalizar_todos_los_procesos
 * - Itera las colas NEW y READY, finaliza cada PCB usando finalizar_proceso.
 * - Se llama cuando se detecta corrupción de memoria (BSOD).
 */
static void finalizar_todos_los_procesos(){
	log_error(logger, "BSOD: finalizando todos los procesos por corrupción de memoria");

	pthread_mutex_lock(&mutex_new);
	while (!list_is_empty(cola_new)){
		t_pcb* pcb = list_remove(cola_new, 0);
		finalizar_proceso(pcb, "CORRUPCIÓN DE MEMORIA");
	}
	pthread_mutex_unlock(&mutex_new);

	pthread_mutex_lock(&mutex_ready);
	while (!list_is_empty(cola_ready)){
		t_pcb* pcb = list_remove(cola_ready, 0);
		finalizar_proceso(pcb, "CORRUPCIÓN DE MEMORIA");
	}
	pthread_mutex_unlock(&mutex_ready);
}

/*
Hilo encargado de escuchar mensajes desde Kernel Memory.
Por convención, la recepción del byte 'C' indica corrupción de memoria.
Al recibirlo se activa `bsod_flag`, se finalizan procesos y se termina el scheduler.
*/
void* planificador_kernel_memory_listener(void* _unused){
	(void)_unused;
	char codigo;
	pthread_mutex_lock(&mutex_bsod);
	bool bsod = bsod_flag;
	pthread_mutex_unlock(&mutex_bsod);
	while (!bsod){
		ssize_t r = recv(fd_kernel_memory, &codigo, 1, 0);
		if (r <= 0) {
			/* desconexión o nada por leer: esperar un poco */
			sleep(1);
			continue;
		}
		/* Convención: 'C' -> corrupción de memoria */
		if (codigo == 'C'){
			pthread_mutex_lock(&mutex_bsod);
			bsod_flag = true;
			bsod = true;
			pthread_mutex_unlock(&mutex_bsod);
			log_error(logger, "Notificación de Kernel Memory: corrupción detectada (BSOD)");
			finalizar_todos_los_procesos();
			log_error(logger, "Kernel Scheduler finaliza por BSOD");
			close(fd_kernel_memory);
			_exit(EXIT_FAILURE); /* salida inmediata del proceso */
		}
	}
	return NULL;
}

void crear_proceso_nuevo(char* path_instrucciones, uint32_t pid){
	/* Crear PCB usando la función utilitaria para inicializar todos los campos */
	t_pcb* nuevo_pcb = pcb_crear(pid, 0);
	if (!nuevo_pcb) return;

	log_info(logger, "## (%u) Se crea el proceso - Estado: %s", nuevo_pcb->pid, pcb_nombre_estado(nuevo_pcb->estado));

	pthread_mutex_lock(&mutex_new);
	list_add(cola_new, nuevo_pcb);
	pthread_mutex_unlock(&mutex_new);
}