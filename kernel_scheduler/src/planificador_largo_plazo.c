#include <planificador_largo_plazo.h>

#include <utils/utils.h>
#include <commons/collections/list.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/socket.h>
#include <unistd.h>

/* Logger y descriptor del socket con Kernel Memory (definidos en main.c) */
extern t_log* logger;
extern int fd_kernel_memory;

/* Colas de procesos: NEW y READY */
static t_list* cola_new;   // lista de t_pcb* en estado NEW
static t_list* cola_ready; // lista de t_pcb* en estado READY

/* Sincronización para acceso concurrente a las colas */
static pthread_mutex_t mutex_new = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t mutex_ready = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond_ready = PTHREAD_COND_INITIALIZER; // notifica al planificador corto plazo

/* Bandera atómica que indica que ocurrió un BSOD (corrupción de memoria) */
static atomic_bool bsod_flag = ATOMIC_VAR_INIT(false);

void iniciar_planificacion_largo_plazo(){
    cola_new = list_create();
	cola_ready = list_create();

	pthread_t hilo_new_to_ready;
    pthread_create(&hilo_new_to_ready, NULL, (void*)planificador_new_to_ready, NULL);
	pthread_detach(hilo_new_to_ready);

    pthread_t hilo_km;
    pthread_create(&hilo_km, NULL, (void*)planificador_kernel_memory_listener, NULL);
    pthread_detach(hilo_km);
}

void planificador_new_to_ready(){
	pthread_mutex_lock(&mutex_new);
	while (!list_is_empty(cola_new)){
		t_pcb* pcb = list_remove(cola_new, 0);
		if (pcb){
			pthread_mutex_lock(&mutex_ready);
			list_add(cola_ready, pcb);
			pthread_mutex_unlock(&mutex_ready);
			log_info(logger, "Proceso pid=%u movido de NEW a READY", pcb->pid);
		}
	}
	pthread_mutex_unlock(&mutex_new);
	pthread_cond_broadcast(&cond_ready);
}

/*
 * finalizar_todos_los_procesos
 * - Itera las colas NEW y READY, libera cada PCB y loguea la finalización.
 * - Se llama cuando se detecta corrupción de memoria para limpiar estado.
 */
static void finalizar_todos_los_procesos(){
	log_warning(logger, "BSOD: finalizando todos los procesos por corrupción de memoria");

	pthread_mutex_lock(&mutex_new);
	while (!list_is_empty(cola_new)){
		t_pcb* pcb = list_remove(cola_new, 0);
		if (pcb) log_info(logger, "Finalizando proceso (NEW) pid=%u", pcb->pid);
		free(pcb);
	}
	pthread_mutex_unlock(&mutex_new);

	pthread_mutex_lock(&mutex_ready);
	while (!list_is_empty(cola_ready)){
		t_pcb* pcb = list_remove(cola_ready, 0);
		if (pcb) log_info(logger, "Finalizando proceso (READY) pid=%u", pcb->pid);
		free(pcb);
	}
	pthread_mutex_unlock(&mutex_ready);
}


/*
 * planificador_new_to_ready
 * - Mueve todos los PCBs de la cola NEW a la cola READY.
 * - No realiza comprobaciones de memoria ya que los procesos aún no
 *   tienen memoria asignada según la consigna.
 * - Notifica al planificador de corto plazo mediante `cond_ready`.
 */
/*void planificador_new_to_ready(){
	pthread_mutex_lock(&mutex_new);
	while (!list_is_empty(cola_new)){
		t_pcb* pcb = list_remove(cola_new, 0);
		if (pcb){
			pthread_mutex_lock(&mutex_ready);
			list_add(cola_ready, pcb);
			pthread_mutex_unlock(&mutex_ready);
			log_info(logger, "Proceso pid=%u movido de NEW a READY", pcb->pid);
		}
	}
	pthread_mutex_unlock(&mutex_new);
	pthread_cond_broadcast(&cond_ready);
}
*/

/*
 * thread_new_to_ready
 * - Hilo que periódicamente ejecuta `planificador_new_to_ready`.
 * - Se ejecuta hasta que `bsod_flag` se active.
 */
static void* thread_new_to_ready(void* _unused){
	(void)_unused;
	while (!atomic_load(&bsod_flag)){
		planificador_new_to_ready();
		sleep(1); // evita busy-wait; frecuencia configurable
	}
	return NULL;
}


/*
 * thread_kernel_memory_listener
 * - Hilo encargado de escuchar mensajes desde Kernel Memory.
 * - Por simplicidad se define que la recepción del byte 'C' indica
 *   corrupción de memoria. Al recibirlo se activa `bsod_flag`, se
 *   finalizan procesos y se termina el scheduler.
 * - En implementaciones reales se debería usar un protocolo etiquetado.
 */
static void* planificador_kernel_memory_listener(void* _unused){
	(void)_unused;
	char codigo;
	while (!atomic_load(&bsod_flag)){
		ssize_t r = recv(fd_kernel_memory, &codigo, 1, 0);
		if (r <= 0) {
			/* desconexión o nada por leer: esperar un poco */
			sleep(1);
			continue;
		}
		/* Convención: 'C' -> corrupción de memoria */
		if (codigo == 'C'){
			atomic_store(&bsod_flag, true);
			log_error(logger, "Notificación de Kernel Memory: corrupción detectada (BSOD)");
			finalizar_todos_los_procesos();
			log_error(logger, "Kernel Scheduler finaliza por BSOD");
			close(fd_kernel_memory);
			_exit(EXIT_FAILURE); /* salida inmediata del proceso */
		}
	}
	return NULL;
}
