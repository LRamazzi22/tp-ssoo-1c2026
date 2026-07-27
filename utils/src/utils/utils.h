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
#include <errno.h>

typedef enum{
    HANDSHAKE,
    MENSAJE,
    PAQUETE,
    PEDIR_INSTRUCCION,
    RESPUESTA_INSTRUCCION,
    REGISTRAR_PROCESO,
    EJECUTAR_PROCESO,
    DEVOLVER_PROCESO,
    SYSCALL_REQUEST,
    INTERRUPCION_REQUEST,
    OPERACION_IO,
    ACTUALIZAR_CONTEXTO,
    PEDIR_CONTEXTO,
    INTERRUPCION_QUANTUM,
    IO_FINALIZADA,
    LEER_MEMORIA,
    ESCRIBIR_MEMORIA,
    CREAR_SEGMENTO,
    ELIMINAR_SEGMENTO,
    FINALIZAR_PROCESO_KM,
    SOLICITAR_COMPACTACION,
    CONFIRMAR_DESALOJO,
    FIN_COMPACTACION,
    NUEVA_MEMORIA_DISPONIBLE,
    MEMORIA_CORRUPTA,
    RESULTADO_CREAR_SEGMENTO,
    ESCRITURA_OK,
    INFO_SWAP,
    LEER_BLOQUE,
    ESCRIBIR_BLOQUE,
    SUSPENDER_PROCESO,
    DESSUSPENDER_PROCESO,
    INFO_MEMORIA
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

typedef enum {
    EXIT = 1,
    INTERRUPCION = 2,
    SYSCALL_REQUEST_CODE = 3,
    MOTIVO_FIN_QUANTUM = 4,
    SEG_FAULT = 5
} t_motivo_devolucion;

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

typedef struct{
    uint32_t id;
    uint32_t base;
    uint32_t limite;
}t_segmento;

typedef enum {
    NOOP,
    SET,
    MOV_IN,
    MOV_OUT,
    SUM,
    SUB,
    JNZ,
    COPY_MEM,
    MUTEX_CREATE,
    MUTEX_LOCK,
    MUTEX_UNLOCK,
    MEM_ALLOC,
    MEM_FREE,
    SLEEP,
    STDOUT,
    STDIN,
    INIT_PROC,
    EXIT_PROC
} t_nombre_instruccion;

#define SEGUIR_EJECUTANDO      0
#define RESULTADO_SYSCALL      2
#define RESULTADO_INT          3
#define RESULTADO_INT_QUANTUM  4
#define RESULTADO_KS_CAIDO     5   /* el Kernel Scheduler cerró la conexión (BSOD/caída) durante la ejecución */

typedef struct {
    uint32_t pid;
    psw estado;
    uint32_t prioridad;                // Para CMN
    uint32_t prioridad_actual;         // Para Herencia de Prioridades      
    t_registros_cpu registros;         // Contexto
    uint32_t quantum_restante;         // Para RR
    uint32_t tiempo_bloqueado;         // Para SUSPENSION_TIMEOUT
    t_list* mutexes_tomados;           // Lista de nombres de mutex
    time_t tiempo_creacion;            // Para FIFO
    time_t tiempo_entrada_block;       // Para SUSPENSION_TIMEOUT
    uint32_t episodio_block;           // Se incrementa en cada entrada a BLOCK (invalida timers viejos)
    time_t tiempo_suspension;          // Momento en que se suspendió (para desempate en des-suspensión)
    int motivo_devolucion;             // EXIT_PROC, INTERRUPCION, etc
} t_pcb;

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

t_pcb* pcb_crear(uint32_t pid, uint32_t prioridad);
void pcb_destruir(t_pcb* pcb);
void pcb_cambiar_estado(t_pcb* pcb, psw nuevo_estado);
const char* pcb_nombre_estado(psw estado);
void pcb_cambiar_prioridad(t_pcb* pcb, uint32_t nueva_prioridad);

void saludar(char* quien);
t_config* iniciar_config(char* ruta);
t_log* iniciar_logger(char* ruta, char* nombre, int nivel);
void terminar_programa(t_log* logger_destruir, t_config* config_destruir);

void enviar_mensaje(char* mensaje, int socket_cliente);
t_paquete* crear_paquete(int codigo_de_operacion);
void agregar_int_a_paquete(t_paquete* paquete, int num);
void agregar_string_a_paquete(t_paquete *paquete, char *string);
void agregar_a_paquete(t_paquete* paquete, void* valor, int tamanio);
void enviar_paquete(t_paquete* paquete, int socket_cliente);

void eliminar_paquete(t_paquete* paquete);


extern t_log* logger;

void* recibir_buffer(int*, int);


t_list* recibir_paquete(int);
void recibir_mensaje(int);
int recibir_operacion(int);

#endif