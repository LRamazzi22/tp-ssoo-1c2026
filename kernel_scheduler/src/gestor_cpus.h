#ifndef GESTOR_CPUS_H
#define GESTOR_CPUS_H

#include <stdbool.h>
#include <stdint.h>
#include <utils/utils.h>

/* Representa a una CPU conectada al Kernel Scheduler. */
typedef struct {
    int     socket;
    char    id[64];
    bool    libre;
    t_pcb*  pcb_ejecutando;   // NULL si libre
} t_cpu;

void gestor_cpus_inicializar(void);

/* Registra una CPU recién conectada (queda libre) y habilita un turno de
   despacho posteando sem_cpu_libre. */
t_cpu* gestor_cpus_registrar(int socket, const char* id);

/* Quita una CPU desconectada del registro. Devuelve el PCB que estaba
   ejecutando (o NULL si estaba libre) para que el llamador lo reencole. */
t_pcb* gestor_cpus_eliminar(int socket);

t_cpu* gestor_cpus_buscar_por_socket(int socket);
t_cpu* gestor_cpus_buscar_por_pid(uint32_t pid);

/* Toma una CPU libre y la marca ocupada con el PCB dado. NULL si no hay
   ninguna libre. NO toca el semáforo: el turno ya fue consumido por el
   sem_wait(&sem_cpu_libre) del planificador de corto plazo. */
t_cpu* gestor_cpus_asignar(t_pcb* pcb);

/* Libera la CPU (queda disponible) y habilita un turno de despacho. */
void gestor_cpus_liberar(t_cpu* cpu);

bool gestor_cpus_hay_libre(void);

/* CPU que ejecuta el Proceso menos prioritario (mayor número de prioridad).
   NULL si no hay CPUs ocupadas. */
t_cpu* gestor_cpus_menos_prioritaria(void);

/* Envía INTERRUPCION_REQUEST a todas las CPUs ocupadas salvo la del socket
   excluido. Devuelve la cantidad de interrupciones enviadas. */
int gestor_cpus_desalojar_todas(int socket_excluido);

/* Bloquea hasta que todas las CPUs (salvo la del socket excluido) queden
   libres. Se usa durante la compactación. */
void gestor_cpus_esperar_todas_libres(int socket_excluido);

#endif
