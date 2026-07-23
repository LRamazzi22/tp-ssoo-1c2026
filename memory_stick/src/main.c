#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <pthread.h>
#include <sys/socket.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <utils/utils.h>

t_log* logger;
void* memoria;
int tamanio;
int retardo_memoria;

/* Valida que la operación caiga entera dentro de la memoria reservada con
   malloc(). Sin este chequeo, un error de cálculo de direcciones aguas arriba
   (Kernel Memory o CPU) corrompía el heap en silencio en vez de dar error. */
static bool direccion_valida(uint32_t dir_fisica, uint32_t tam, const char* operacion) {
    if (dir_fisica > (uint32_t)tamanio || tam > (uint32_t)tamanio - dir_fisica) {
        log_error(logger, "%s fuera de rango: dir. física %u + %u bytes supera el tamaño del Memory Stick (%d)",
                  operacion, dir_fisica, tam, tamanio);
        return false;
    }
    return true;
}



void procesar_peticiones_kernel_memory(int client_fd){
    while (1) {
        int cod_op = recibir_operacion(client_fd);
        if (cod_op <= 0) {
            log_info(logger, "Se desconectó un cliente (FD: %d)", client_fd);
            break;
        }

    switch (cod_op) {
        case LEER_MEMORIA: {
            // 1. Recibimos la dirección y el tamaño a leer
            t_list* paquete = recibir_paquete(client_fd);
            uint32_t* ptr_dir_fisica = list_get(paquete, 0);
            uint32_t* ptr_tamanio = list_get(paquete, 1);

            uint32_t dir_fisica = *ptr_dir_fisica;
            uint32_t tamanio = *ptr_tamanio;

            // 2. Simulamos el retardo de hardware
            usleep(retardo_memoria * 1000);

            // 3. Extraemos la información de nuestra RAM virtual
            void* datos_leidos = malloc(tamanio);
            if (direccion_valida(dir_fisica, tamanio, "Lectura")) {
                memcpy(datos_leidos, memoria + dir_fisica, tamanio);
            } else {
                memset(datos_leidos, 0, tamanio);
            }

            // 4. Log Obligatorio
            // Nota de color: El enunciado oficial v1.1 dice literalmente "Lectura: ## Lectura de <CANTIDAD ESCRITA> bytes"
            // Seguramente fue un error de copy-paste de la cátedra, pero para cumplirlo al pie de la letra lo ponemos así:
            log_info(logger, "## Lectura de %u bytes", tamanio); 

            // 5. Enviamos de vuelta el contenido leído
            // OJO ACÁ: Usá el enum que corresponda a "respuesta de lectura" en tu protocol.h (ej: RESPUESTA_LECTURA o MENSAJE)
            t_paquete* paquete_respuesta = crear_paquete(IO_FINALIZADA); 
            agregar_a_paquete(paquete_respuesta, datos_leidos, tamanio);
            enviar_paquete(paquete_respuesta, client_fd);
            eliminar_paquete(paquete_respuesta);

            free(datos_leidos);
            list_destroy_and_destroy_elements(paquete, free);
            break;
        }
        case ESCRIBIR_MEMORIA: {
            t_list* paquete = recibir_paquete(client_fd);

            uint32_t* ptr_dir_fisica = list_get(paquete, 0);
            uint32_t* ptr_tamanio = list_get(paquete, 1);
            void* datos_a_escribir = list_get(paquete, 2);

            uint32_t dir_fisica = *ptr_dir_fisica;
            uint32_t tamanio = *ptr_tamanio;

            // 2. Simulamos el retardo de hardware
            usleep(retardo_memoria * 1000);

            // 3. Escribimos en el chip virtual
            if (direccion_valida(dir_fisica, tamanio, "Escritura")) {
                memcpy(memoria + dir_fisica, datos_a_escribir, tamanio);
            }

            // 4. Log obligatorio
            log_info(logger, "## Escritura de %u bytes", tamanio);

            if (direccion_valida(dir_fisica, tamanio, "Escritura")) {
                char* texto_prueba = malloc(tamanio + 1);
                memcpy(texto_prueba, memoria + dir_fisica, tamanio);
                texto_prueba[tamanio] = '\0';
                log_debug(logger, "En la dir física %u se escribieron %u bytes: %s", dir_fisica, tamanio, texto_prueba);
                free(texto_prueba);
            }


            list_destroy_and_destroy_elements(paquete, free);

            // 5. Devolvemos la confirmación ¡AHORA CON UN DATO ADENTRO!
            t_paquete* paquete_ok = crear_paquete(IO_FINALIZADA);
            int confirmacion = 1;
            agregar_a_paquete(paquete_ok, &confirmacion, sizeof(int)); // <-- El parche antibloqueo
            enviar_paquete(paquete_ok, client_fd);
            eliminar_paquete(paquete_ok);

            break;
        }
        }
        
    }
}
void* escuchar_kernel_memory(void* arg) {
    int fd_km = *(int*)arg;
    free(arg);
    procesar_peticiones_kernel_memory(fd_km);
    return NULL;
}

void* atender_cliente(void* arg) {
    int client_fd = *(int*)arg;
    free(arg);

    t_tipo_modulo tipo;
    char identificador[64];

    if (recibir_handshake(client_fd, &tipo, identificador, sizeof(identificador)) == -1) {
        log_error(logger, "Error al recibir handshake");
        liberar_conexion(client_fd);
        return NULL;
    }

    switch (tipo) {
        case MODULO_CPU:
            log_info(logger, "## CPU %s Conectada", identificador);
            break;
        default:
            log_warning(logger, "Módulo inesperado conectado: %s", nombre_modulo(tipo));
            break;
    }

    // ¡ACÁ ESTÁ LA MAGIA! 
    // Llamamos a la función que procesa la memoria y se queda en el while(1)
    procesar_peticiones_kernel_memory(client_fd);

    liberar_conexion(client_fd);
    return NULL;
}

int main(int argc, char* argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Tamaño]\n", argv[0]);
        return EXIT_FAILURE;
    }

    char* tamanio_str = argv[2];
    tamanio = atoi(tamanio_str);

    t_config* config = config_create(argv[1]);
    if (config == NULL) {
        fprintf(stderr, "Error al leer archivo de configuración: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    /* Un archivo de log por Memory Stick: se corren varios a la vez y, con un
       nombre fijo, todos escribían mezclado en el mismo archivo. */
    char* puerto_log = config_get_string_value(config, "PUERTO_ESCUCHA");
    char log_file[64];
    snprintf(log_file, sizeof(log_file), "memory_stick_%s.log",
             puerto_log ? puerto_log : tamanio_str);

    logger = log_create(log_file, "MEMORY_STICK", true,
                         log_level_from_string(config_get_string_value(config, "LOG_LEVEL")));

    retardo_memoria = config_get_int_value(config, "MEMORY_DELAY");
    // Reservar memoria con malloc
    memoria = malloc(tamanio);
    if (memoria == NULL) {
        log_error(logger, "Error al reservar %d bytes de memoria", tamanio);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }
    memset(memoria, 0, tamanio);
    log_info(logger, "Memoria reservada: %d bytes", tamanio);

    char* puerto_escucha_cfg = config_get_string_value(config, "PUERTO_ESCUCHA");

    // Conectar a Kernel Memory
    char* ip_km = config_get_string_value(config, "IP_KERNEL_MEMORY");
    char* puerto_km = config_get_string_value(config, "PUERTO_KERNEL_MEMORY");

    int fd_kernel_memory = crear_conexion(logger, ip_km, puerto_km);
    if (fd_kernel_memory == -1) {
        log_error(logger, "No se pudo conectar a Kernel Memory");
        free(memoria);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    // Identificador para KM: "tamanio;puerto_escucha".
    // KM usa el tamaño para el mapa global de memoria y el puerto para que las
    // CPUs puedan conectarse directamente a este Memory Stick.
    char handshake_id[64];
    snprintf(handshake_id, sizeof(handshake_id), "%s;%s", tamanio_str, puerto_escucha_cfg);

    if (enviar_handshake(fd_kernel_memory, MODULO_MEMORY_STICK, handshake_id) == -1) {
        log_error(logger, "Error en handshake con Kernel Memory");
        liberar_conexion(fd_kernel_memory);
        free(memoria);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    log_info(logger, "## Conectado a Kernel Memory");

    int* fd_km_ptr = malloc(sizeof(int));
    *fd_km_ptr = fd_kernel_memory;
    pthread_t hilo_km;
    pthread_create(&hilo_km, NULL, escuchar_kernel_memory, fd_km_ptr);
    pthread_detach(hilo_km);

    // Iniciar servidor para CPUs
    char* puerto = config_get_string_value(config, "PUERTO_ESCUCHA");
    int server_fd = iniciar_servidor(logger, puerto);
    if (server_fd == -1) {
        log_error(logger, "No se pudo iniciar el servidor");
        liberar_conexion(fd_kernel_memory);
        free(memoria);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    log_info(logger, "Memory Stick lista - Escuchando en puerto %s", puerto);

    // Loop de aceptación de conexiones (multihilo)
    while (1) {
        int client_fd = esperar_cliente(logger, server_fd);
        if (client_fd == -1) continue;

        int* fd_ptr = malloc(sizeof(int));
        *fd_ptr = client_fd;

        pthread_t thread;
        pthread_create(&thread, NULL, atender_cliente, fd_ptr);
        pthread_detach(thread);
    }

    free(memoria);
    config_destroy(config);
    log_destroy(logger);
    return EXIT_SUCCESS;
}
