#ifndef SYSCALL_HANDLER_H_
#define SYSCALL_HANDLER_H_

#include <stdint.h>

typedef enum {
    SYSCALL_RESULTADO_BLOQUEAR,
    SYSCALL_RESULTADO_FINALIZAR,
    SYSCALL_RESULTADO_CONTINUAR
} t_resultado_syscall;

t_resultado_syscall syscall_handler_procesar(uint32_t pid,
                                             const char* nombre,
                                             const char* parametro1,
                                             const char* parametro2);

#endif
