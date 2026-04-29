#ifndef UTILS_H
#define UTILS_H

#include<stdio.h>
#include<stdlib.h>
#include<signal.h>
#include<unistd.h>
#include<sys/socket.h>
#include<netdb.h>
#include<string.h>
#include<commons/log.h>
#include<commons/string.h>
#include<commons/config.h>
#include<commons/collections/list.h>
#include<assert.h>

typedef enum{
    HANDSHAKE,
    PAQUETE,
    PEDIR_INSTRUCCION
} op_code;

typedef enum{
    NEW,
    READY,
    EXEC,
    BLOCK,
    EXIT_PROCESS,
    SUSP_READY,
    SUSP_BLOCK
} psw;

typedef struct{
    uint32_t PC; //program counter
    uint8_t AX; //registro numerico de proposito general
    uint8_t BX;
    uint8_t CX;
    uint8_t DX;
    uint32_t EAX;
    uint32_t EBX;
    uint32_t ECX;
    uint32_t EDX;
    uint32_t SI; //direccion logica de memoria origen
    uint32_t DI; //direccion logica de memoria destino

}t_registros_cpu;

typedef enum {
    NOOP,
    SET,
    MOV_IN,
    MOV_OUT,
    SUM,
    SUB,
    JNZ,
    COPY_MEM
} t_nombre_instruccion;

typedef struct {
    uint32_t pid;
    psw psw;
}t_pcb;

typedef struct{
    uint32_t pid;
    t_registros_cpu registros;
}t_contexto_ejecucion;


typedef struct
{
	int size;
	void* stream;
} t_buffer;

typedef struct
{
	op_code codigo_operacion;
	t_buffer* buffer;
} t_paquete;

void saludar(char* quien);
t_config* iniciar_config(char* ruta);
t_log* iniciar_logger(char* ruta, char* nombre, int nivel);
void terminar_programa(t_log* logger_destruir, t_config* config_destruir);
int crear_conexion(char* ip, char* puerto);
void enviar_mensaje(char* mensaje, int socket_cliente);
t_paquete* crear_paquete(int codigo_de_operacion);
void agregar_int_a_paquete(t_paquete* paquete, int num);
void agregar_a_paquete(t_paquete* paquete, void* valor, int tamanio);
void enviar_paquete(t_paquete* paquete, int socket_cliente);
void liberar_conexion(int socket_cliente);
void eliminar_paquete(t_paquete* paquete);


extern t_log* logger;

void* recibir_buffer(int*, int);

int iniciar_servidor(char* puerto, t_log* logger);
int esperar_cliente(int socket_servidor, t_log* logger, char* mensaje);
t_list* recibir_paquete(int);
void recibir_mensaje(int);
int recibir_operacion(int);

#endif