#ifndef PLANIFICADOR_LARGO_PLAZO_H
#define PLANIFICADOR_LARGO_PLAZO_H

/**
 * Inicializa la planificación de largo plazo.
 * - Crea las colas internas
 * - Inicia el hilo que mueve procesos de NEW a READY
 * - Inicia el hilo que escucha notificaciones de Kernel Memory
 */
void iniciar_planificacion_largo_plazo();

/**
 * Transfiere todos los procesos de la cola NEW a la cola READY.
 * Según la consigna, esto se puede hacer sin restricción de memoria,
 * ya que los procesos aún no tienen memoria asignada.
 */
void planificador_new_to_ready();

#endif