#include "utils.h"
#include <time.h>

t_pcb* pcb_crear(uint32_t pid, uint32_t prioridad) {
    t_pcb* pcb = (t_pcb*)malloc(sizeof(t_pcb));
    if (pcb == NULL) {
        return NULL;
    }

    memset(pcb, 0, sizeof(t_pcb));

    pcb->pid = pid;
    pcb->prioridad = prioridad;
	pcb->prioridad_actual = prioridad;
    pcb->estado = NEW;
    memset(&pcb->registros, 0, sizeof(t_registros_cpu));
    pcb->quantum_restante = 0xFFFFFFFF;
    pcb->tiempo_creacion = time(NULL);
    pcb->tiempo_entrada_block = 0;
    pcb->episodio_block = 0;
    pcb->tiempo_suspension = 0;
    pcb->mutexes_tomados = list_create();

    return pcb;
}

void pcb_destruir(t_pcb* pcb) {
    if (pcb == NULL) {
        return;
    }

    if (pcb->mutexes_tomados != NULL) {
        list_destroy_and_destroy_elements(pcb->mutexes_tomados, free);
    }

    free(pcb);
}

void pcb_cambiar_estado(t_pcb* pcb, psw nuevo_estado) {
    if (pcb == NULL) {
        return;
    }

    psw estado_anterior = pcb->estado;
    pcb->estado = nuevo_estado;

    if (logger != NULL) {
        log_info(logger, "## (%u) Pasa del estado %s al estado %s",
                 pcb->pid,
                 pcb_nombre_estado(estado_anterior),
                 pcb_nombre_estado(nuevo_estado));
    }

    if (nuevo_estado == BLOCK) {
        pcb->tiempo_entrada_block = time(NULL);
        pcb->episodio_block++;   // invalida cualquier timer de suspensión de un BLOCK anterior
    }
}

void pcb_cambiar_prioridad(t_pcb* pcb, uint32_t nueva_prioridad) {
	if (pcb == NULL)
	return;

	uint32_t prioridad_anterior = pcb->prioridad_actual;
	if (prioridad_anterior != nueva_prioridad){
		pcb->prioridad_actual = nueva_prioridad;	

		if (logger != NULL) {
			log_info(logger, "## %u Cambio de prioridad: %u - %u", pcb->pid, prioridad_anterior, nueva_prioridad);
		}
	};
}

static const char* NOMBRES_ESTADO[] = {
    [NEW] = "NEW",
    [READY] = "READY",
    [EXEC] = "EXEC",
    [BLOCK] = "BLOCK",
    [EXIT_PROCESS] = "EXIT",
    [SUSP_READY] = "SUSP_READY",
    [SUSP_BLOCK] = "SUSP_BLOCK"
};


const char* pcb_nombre_estado(psw estado) {
    if (estado >= 0 && estado <= SUSP_BLOCK) {
        return NOMBRES_ESTADO[estado];
    }
    return "UNKNOWN";
}


void saludar(char *quien)
{
	printf("Hola desde %s!!\n", quien);
}

t_config *iniciar_config(char *ruta)
{
	t_config *nuevo_config = config_create(ruta);
	if (nuevo_config == NULL)
	{
		perror("Error al intentar cargar el config");
		exit(EXIT_FAILURE);
	}

	return nuevo_config;
}

t_log *iniciar_logger(char *ruta, char *nombre, int nivel)
{
	t_log *nuevo_logger = log_create(ruta, nombre, 1, nivel);

	if (nuevo_logger == NULL)
	{
		printf("Error con el logger");
		exit(1);
	}

	return nuevo_logger;
}

void terminar_programa(t_log *logger_destruir, t_config *config_destruir)
{
	log_destroy(logger_destruir);
	config_destroy(config_destruir);
}

void *serializar_paquete(t_paquete *paquete, int bytes)
{
	void *magic = malloc(bytes);
	int desplazamiento = 0;

	memcpy(magic + desplazamiento, &(paquete->codigo_operacion), sizeof(int));
	desplazamiento += sizeof(int);
	memcpy(magic + desplazamiento, &(paquete->buffer->size), sizeof(int));
	desplazamiento += sizeof(int);
	memcpy(magic + desplazamiento, paquete->buffer->stream, paquete->buffer->size);
	desplazamiento += paquete->buffer->size;

	return magic;
}

void enviar_mensaje(char *mensaje, int socket_cliente)
{
	t_paquete *paquete = malloc(sizeof(t_paquete));

	paquete->codigo_operacion = MENSAJE;
	paquete->buffer = malloc(sizeof(t_buffer));
	paquete->buffer->size = strlen(mensaje) + 1;
	paquete->buffer->stream = malloc(paquete->buffer->size);
	memcpy(paquete->buffer->stream, mensaje, paquete->buffer->size);

	int bytes = paquete->buffer->size + 2 * sizeof(int);

	void *a_enviar = serializar_paquete(paquete, bytes);

	send(socket_cliente, a_enviar, bytes, 0);

	free(a_enviar);
	eliminar_paquete(paquete);
}

void crear_buffer(t_paquete *paquete)
{
	paquete->buffer = malloc(sizeof(t_buffer));
	paquete->buffer->size = 0;
	paquete->buffer->stream = NULL;
}

t_paquete *crear_paquete(int codigo_de_operacion)
{
	t_paquete *paquete = malloc(sizeof(t_paquete));
	paquete->codigo_operacion = codigo_de_operacion;
	crear_buffer(paquete);
	return paquete;
}

void agregar_a_paquete(t_paquete *paquete, void *valor, int tamanio)
{
	paquete->buffer->stream = realloc(paquete->buffer->stream, paquete->buffer->size + tamanio + sizeof(int));

	memcpy(paquete->buffer->stream + paquete->buffer->size, &tamanio, sizeof(int));
	memcpy(paquete->buffer->stream + paquete->buffer->size + sizeof(int), valor, tamanio);

	paquete->buffer->size += tamanio + sizeof(int);
}

void agregar_int_a_paquete(t_paquete *paquete, int num)
{
	agregar_a_paquete(paquete, &num, sizeof(int));
}

void agregar_string_a_paquete(t_paquete *paquete, char *string)
{
	int tamanio = strlen(string) + 1;
	agregar_a_paquete(paquete, string, tamanio);
}

void enviar_paquete(t_paquete *paquete, int socket_cliente)
{
	int bytes = paquete->buffer->size + 2 * sizeof(int);
	void *a_enviar = serializar_paquete(paquete, bytes);

	send(socket_cliente, a_enviar, bytes, 0);

	free(a_enviar);
}

void eliminar_paquete(t_paquete *paquete)
{
	free(paquete->buffer->stream);
	free(paquete->buffer);
	free(paquete);
}

// funciones servidor

int recibir_operacion(int socket_cliente)
{
	int cod_op;
	if (recv(socket_cliente, &cod_op, sizeof(int), MSG_WAITALL) > 0)
		return cod_op;
	else
	{
		close(socket_cliente);
		return -1;
	}
}

void *recibir_buffer(int *size, int socket_cliente)
{
	void *buffer;

	recv(socket_cliente, size, sizeof(int), MSG_WAITALL);
	buffer = malloc(*size);
	if (*size > 0)
		recv(socket_cliente, buffer, *size, MSG_WAITALL);

	return buffer;
}

void recibir_mensaje(int socket_cliente)
{
	int size;
	char *buffer = recibir_buffer(&size, socket_cliente);
	log_info(logger, "Me llego el mensaje %s", buffer);
	free(buffer);
}

t_list *recibir_paquete(int socket_cliente)
{
	int size;
	int desplazamiento = 0;
	void *buffer;
	t_list *valores = list_create();
	int tamanio;

	buffer = recibir_buffer(&size, socket_cliente);
	while (desplazamiento < size)
	{
		memcpy(&tamanio, buffer + desplazamiento, sizeof(int));
		desplazamiento += sizeof(int);
		char *valor = malloc(tamanio);
		memcpy(valor, buffer + desplazamiento, tamanio);
		desplazamiento += tamanio;
		list_add(valores, valor);
	}
	free(buffer);
	return valores;
}