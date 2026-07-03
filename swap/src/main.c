#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <utils/utils.h>
#include <commons/collections/list.h>

/* ── Módulo SWAP ──────────────────────────────────────────────────────
 * Persiste la memoria de los Procesos suspendidos en un único archivo,
 * dividido internamente en bloques de tamaño BLOCK_SIZE. Toda operación
 * es siempre de exactamente 1 bloque.
 *
 * Contrato con Kernel Memory (framing de agregar_*_a_paquete):
 *   - Al conectar, SWAP envía INFO_SWAP { int block_size, int cantidad_bloques }.
 *   - ESCRIBIR_BLOQUE (KM→SWAP): { int num_bloque, <BLOCK_SIZE bytes> }
 *                     respuesta (SWAP→KM): ESCRIBIR_BLOQUE { int confirmacion }
 *   - LEER_BLOQUE    (KM→SWAP): { int num_bloque }
 *                     respuesta (SWAP→KM): LEER_BLOQUE { <BLOCK_SIZE bytes> }
 * ──────────────────────────────────────────────────────────────────── */

t_log* logger;
t_config* config_global;

static int      swap_fd        = -1;    /* descriptor del archivo de SWAP */
static uint32_t block_size     = 0;
static uint32_t swap_file_size = 0;
static uint32_t cantidad_bloques = 0;
static pthread_mutex_t mutex_archivo = PTHREAD_MUTEX_INITIALIZER;

/* Escribe un bloque completo en el archivo. Devuelve 0 si OK. */
static int escribir_bloque(uint32_t num_bloque, const void* datos) {
    if (num_bloque >= cantidad_bloques) {
        log_error(logger, "ESCRIBIR_BLOQUE: bloque %u fuera de rango (max %u)",
                  num_bloque, cantidad_bloques - 1);
        return -1;
    }
    off_t offset = (off_t)num_bloque * block_size;

    pthread_mutex_lock(&mutex_archivo);
    ssize_t escritos = pwrite(swap_fd, datos, block_size, offset);
    pthread_mutex_unlock(&mutex_archivo);

    if (escritos != (ssize_t)block_size) {
        log_error(logger, "ESCRIBIR_BLOQUE: pwrite falló (%s)", strerror(errno));
        return -1;
    }
    return 0;
}

/* Lee un bloque completo del archivo hacia 'out' (block_size bytes). */
static int leer_bloque(uint32_t num_bloque, void* out) {
    if (num_bloque >= cantidad_bloques) {
        log_error(logger, "LEER_BLOQUE: bloque %u fuera de rango (max %u)",
                  num_bloque, cantidad_bloques - 1);
        return -1;
    }
    off_t offset = (off_t)num_bloque * block_size;

    pthread_mutex_lock(&mutex_archivo);
    ssize_t leidos = pread(swap_fd, out, block_size, offset);
    pthread_mutex_unlock(&mutex_archivo);

    if (leidos != (ssize_t)block_size) {
        log_error(logger, "LEER_BLOQUE: pread falló (%s)", strerror(errno));
        return -1;
    }
    return 0;
}

/* Informa a Kernel Memory el tamaño de bloque y el tamaño total del SWAP. */
static void informar_a_kernel_memory(int fd_km) {
    t_paquete* pkt = crear_paquete(INFO_SWAP);
    agregar_int_a_paquete(pkt, (int)block_size);
    agregar_int_a_paquete(pkt, (int)cantidad_bloques);
    enviar_paquete(pkt, fd_km);
    eliminar_paquete(pkt);
    log_debug(logger, "INFO_SWAP enviado a KM: block_size=%u, bloques=%u",
              block_size, cantidad_bloques);
}

/* Atiende los pedidos de bloques del Kernel Memory. */
static void atender_kernel_memory(int fd_km) {
    while (1) {
        int cod_op = recibir_operacion(fd_km);
        if (cod_op <= 0) {
            log_info(logger, "Kernel Memory desconectado");
            break;
        }

        switch (cod_op) {

        case ESCRIBIR_BLOQUE: {
            t_list* campos = recibir_paquete(fd_km);
            if (!campos || list_size(campos) < 2) {
                if (campos) list_destroy_and_destroy_elements(campos, free);
                log_error(logger, "ESCRIBIR_BLOQUE: paquete incompleto");
                break;
            }
            uint32_t num_bloque = *(uint32_t*)list_get(campos, 0);
            void*    contenido  = list_get(campos, 1);

            int resultado = escribir_bloque(num_bloque, contenido);

            log_info(logger, "## Escritura del bloque: %u", num_bloque);

            t_paquete* resp = crear_paquete(ESCRIBIR_BLOQUE);
            int confirmacion = (resultado == 0) ? 1 : 0;
            agregar_int_a_paquete(resp, confirmacion);
            enviar_paquete(resp, fd_km);
            eliminar_paquete(resp);

            list_destroy_and_destroy_elements(campos, free);
            break;
        }

        case LEER_BLOQUE: {
            t_list* campos = recibir_paquete(fd_km);
            if (!campos || list_size(campos) < 1) {
                if (campos) list_destroy_and_destroy_elements(campos, free);
                log_error(logger, "LEER_BLOQUE: paquete incompleto");
                break;
            }
            uint32_t num_bloque = *(uint32_t*)list_get(campos, 0);
            list_destroy_and_destroy_elements(campos, free);

            void* datos = malloc(block_size);
            memset(datos, 0, block_size);
            leer_bloque(num_bloque, datos);

            log_info(logger, "## Lectura del bloque: %u", num_bloque);

            t_paquete* resp = crear_paquete(LEER_BLOQUE);
            agregar_a_paquete(resp, datos, block_size);
            enviar_paquete(resp, fd_km);
            eliminar_paquete(resp);
            free(datos);
            break;
        }

        default:
            log_warning(logger, "Operación desconocida desde KM: %d", cod_op);
            break;
        }
    }
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Uso: %s [Archivo Config]\n", argv[0]);
        return EXIT_FAILURE;
    }

    t_config* config = config_create(argv[1]);
    if (config == NULL) {
        fprintf(stderr, "Error al leer archivo de configuración: %s\n", argv[1]);
        return EXIT_FAILURE;
    }
    config_global = config;

    logger = log_create("swap.log", "SWAP", true,
                        log_level_from_string(config_get_string_value(config, "LOG_LEVEL")));
    if (logger == NULL) {
        config_destroy(config);
        return EXIT_FAILURE;
    }

    /* ── Parámetros del archivo de SWAP ── */
    char* swap_file_path = config_get_string_value(config, "SWAP_FILE_PATH");
    swap_file_size = (uint32_t)config_get_int_value(config, "SWAP_FILE_SIZE");
    block_size     = (uint32_t)config_get_int_value(config, "BLOCK_SIZE");

    if (block_size == 0 || swap_file_size == 0) {
        log_error(logger, "BLOCK_SIZE y SWAP_FILE_SIZE deben ser mayores a 0");
        config_destroy(config); log_destroy(logger);
        return EXIT_FAILURE;
    }
    cantidad_bloques = swap_file_size / block_size;
    if (cantidad_bloques == 0) {
        log_error(logger, "SWAP_FILE_SIZE (%u) menor a BLOCK_SIZE (%u)", swap_file_size, block_size);
        config_destroy(config); log_destroy(logger);
        return EXIT_FAILURE;
    }

    /* Crear el archivo de SWAP (inicia siempre libre). */
    swap_fd = open(swap_file_path, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (swap_fd == -1) {
        log_error(logger, "No se pudo abrir/crear el archivo de SWAP '%s' (%s)",
                  swap_file_path, strerror(errno));
        config_destroy(config); log_destroy(logger);
        return EXIT_FAILURE;
    }
    if (ftruncate(swap_fd, swap_file_size) == -1) {
        log_error(logger, "No se pudo dimensionar el archivo de SWAP a %u bytes (%s)",
                  swap_file_size, strerror(errno));
        close(swap_fd); config_destroy(config); log_destroy(logger);
        return EXIT_FAILURE;
    }
    log_info(logger, "Archivo de SWAP '%s' listo: %u bytes, %u bloques de %u bytes",
             swap_file_path, swap_file_size, cantidad_bloques, block_size);

    /* ── Conexión a Kernel Memory ── */
    char* ip_km = config_get_string_value(config, "IP_KERNEL_MEMORY");
    char* puerto_km = config_get_string_value(config, "PUERTO_KERNEL_MEMORY");

    int fd_kernel_memory = crear_conexion(logger, ip_km, puerto_km);
    if (fd_kernel_memory == -1) {
        log_error(logger, "No se pudo conectar a Kernel Memory");
        close(swap_fd); config_destroy(config); log_destroy(logger);
        return EXIT_FAILURE;
    }

    if (enviar_handshake(fd_kernel_memory, MODULO_SWAP, NULL) == -1) {
        log_error(logger, "Error en handshake con Kernel Memory");
        liberar_conexion(fd_kernel_memory);
        close(swap_fd); config_destroy(config); log_destroy(logger);
        return EXIT_FAILURE;
    }

    log_info(logger, "## Conectado a Kernel Memory");

    /* Informar tamaño de bloque y tamaño total del SWAP. */
    informar_a_kernel_memory(fd_kernel_memory);

    /* Atender pedidos de lectura/escritura de bloques. */
    atender_kernel_memory(fd_kernel_memory);

    liberar_conexion(fd_kernel_memory);
    close(swap_fd);
    config_destroy(config);
    log_destroy(logger);
    return EXIT_SUCCESS;
}
