#ifndef PLANIFICADOR_MEDIANO_PLAZO_H
#define PLANIFICADOR_MEDIANO_PLAZO_H

#include <stdbool.h>
#include <stdint.h>
#include <commons/collections/list.h>
#include <commons/config.h>
#include <utils/utils.h>

/* Inicializa el planificador de mediano plazo. Lanza el hilo que atiende la
   des-suspensión. 'suspension_timeout_ms' es el SUSPENSION_TIMEOUT del config. */
void iniciar_planificacion_mediano_plazo(int suspension_timeout_ms);

/* Se llama justo después de que un Proceso entra a BLOCK (IO o mutex).
   Arranca un timer: si al vencer SUSPENSION_TIMEOUT el Proceso sigue en el
   mismo BLOCK, se lo mueve a SUSP.BLOCK y se piden sus segmentos a SWAP. */
void mediano_plazo_al_bloquear(t_pcb* pcb);

/* Se llama cuando termina el bloqueo de un Proceso (fin de IO o mutex liberado).
   - Si el Proceso estaba SUSP.BLOCK: pasa a SUSP.READY, queda a la espera de
     des-suspensión y devuelve true (el llamador NO debe encolarlo en READY).
   - Si estaba en BLOCK normal: devuelve false (el llamador lo encola en READY). */
bool mediano_plazo_fin_bloqueo(t_pcb* pcb);

/* Señala que se liberó/agregó/compactó memoria: dispara un intento de
   des-suspender Procesos en SUSP.READY. No bloquea. */
void mediano_plazo_notificar_memoria_disponible(void);

/* Deben rodear a la eliminación+destrucción de un PCB, para no liberarlo
   mientras un timer de suspensión está evaluando su estado. */
void mediano_plazo_lock_estados(void);
void mediano_plazo_unlock_estados(void);

/* Extrae y devuelve todos los Procesos en SUSP.READY.
   El llamador pasa a ser dueño de la lista y debe destruirla con list_destroy(). */
t_list* mediano_plazo_extraer_suspendidos(void);

#endif
