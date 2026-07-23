#ifndef SYSCALL_HANDLER_H_
#define SYSCALL_HANDLER_H_

#include <stdint.h>

typedef enum {
    SYSCALL_RESULTADO_BLOQUEAR,
    SYSCALL_RESULTADO_FINALIZAR,
    SYSCALL_RESULTADO_CONTINUAR,
    SYSCALL_RESULTADO_VOLVER_A_CPU
} t_resultado_syscall;

t_resultado_syscall syscall_handler_procesar(uint32_t pid,
                                             const char* nombre,
                                             const char* parametro1,
                                             const char* parametro2);

/* Lee un cod_op de Kernel Memory salteando mensajes asincrónicos
   (NUEVA_MEMORIA_DISPONIBLE dispara des-suspensión; MEMORIA_CORRUPTA = BSOD).
   El llamador debe tener tomado mutex_km_write. */
int leer_operacion_km_skip_async(void);

#endif
