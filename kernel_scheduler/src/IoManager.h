#ifndef IO_MANAGER_H_
#define IO_MANAGER_H_

#include <stdint.h>
#include <commons/log.h>
#include <utils/utils.h>

void io_manager_inicializar(void);

void io_manager_registrar(char* tipo, int socket_fd);
void io_manager_atender_respuestas(char* tipo, int socket_fd);

void io_manager_encolar_bloqueado(char* tipo, t_pcb* pcb, int parametro_extra,uint32_t dir_fisica, char* parametro_str);

void io_manager_quitar_de_colas_de_espera(t_pcb* pcb);

#endif
