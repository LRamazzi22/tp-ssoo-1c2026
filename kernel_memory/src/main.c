// ============================================================================
// KERNEL_MEMORY/SRC/MAIN.C - VERSIÓN DEFINITIVA
// ============================================================================
// Cambio: Registrar el proceso cuando el CPU se conecta, no al inicio
// ============================================================================
 
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <utils/utils.h>
#include <commons/collections/list.h>
#include <errno.h>
 
t_log* logger;
t_config* config_global;
 
typedef struct {
    uint32_t pid;
    char** instrucciones;
    int num_instrucciones;
} t_proceso;
 
t_list* lista_procesos = NULL;
 
// ============================================================================
// FUNCIONES DE GESTIÓN DE INSTRUCCIONES
// ============================================================================
 
char** cargar_instrucciones_desde_archivo(const char* ruta_archivo, int* cantidad) {
    log_debug(logger, "Intentando abrir: '%s'", ruta_archivo);
    FILE* file = fopen(ruta_archivo, "r");
    if (file == NULL) {
        log_error(logger, "No se pudo abrir archivo: %s", ruta_archivo);
        *cantidad = 0;
        return NULL;
    }
    
    char** instrucciones = malloc(sizeof(char*) * 1000);
    if (instrucciones == NULL) {
        log_error(logger, "Error de memoria al asignar instrucciones");
        fclose(file);
        return NULL;
    }
    
    int contador = 0;
    char linea[512];
    
    while (fgets(linea, sizeof(linea), file) != NULL) {
        int len = strlen(linea);
        if (len > 0 && linea[len-1] == '\n') {
            linea[len-1] = '\0';
            len--;
        }
        
        if (len == 0 || linea[0] == '#') {
            continue;
        }
        
        instrucciones[contador] = malloc(len + 1);
        if (instrucciones[contador] == NULL) {
            log_error(logger, "Error de memoria al copiar instrucción");
            fclose(file);
            return NULL;
        }
        strcpy(instrucciones[contador], linea);
        contador++;
        
        if (contador >= 1000) {
            log_warning(logger, "Máximo de instrucciones alcanzado");
            break;
        }
    }
    
    fclose(file);
    
    instrucciones[contador] = NULL;
    *cantidad = contador;
    
    return instrucciones;
}
 
void registrar_proceso(uint32_t pid, const char* ruta_archivo) {
    log_debug(logger, "registrar_proceso - PID: %u - ruta: '%s'", pid, ruta_archivo);
    if (lista_procesos == NULL) {
        lista_procesos = list_create();
    }
    
    int cantidad = 0;
    char** instrucciones = cargar_instrucciones_desde_archivo(ruta_archivo, &cantidad);
    
    if (instrucciones == NULL) {
        log_error(logger, "No se pudieron cargar instrucciones para PID %u desde %s", pid, ruta_archivo);
        return;
    }
    
    t_proceso* nuevo_proceso = malloc(sizeof(t_proceso));
    if (nuevo_proceso == NULL) {
        log_error(logger, "Error de memoria al crear proceso");
        return;
    }
    
    nuevo_proceso->pid = pid;
    nuevo_proceso->instrucciones = instrucciones;
    nuevo_proceso->num_instrucciones = cantidad;
    
    list_add(lista_procesos, nuevo_proceso);
    
    log_info(logger, "## PID: %u - Proceso Creado", pid);
}
 
char* obtener_instruccion(uint32_t pid, int pc) {
    if (lista_procesos == NULL) {
        log_error(logger, "PID: %u - Lista de procesos vacía", pid);
        return NULL;
    }
    
    for (int i = 0; i < list_size(lista_procesos); i++) {
        t_proceso* proc = (t_proceso*)list_get(lista_procesos, i);
        
        if (proc->pid == pid) {
            if (pc < 0 || pc >= proc->num_instrucciones) {
                log_warning(logger, "PID: %u - PC: %d fuera de rango (máximo: %d)", 
                            pid, pc, proc->num_instrucciones - 1);
                return NULL;
            }
            
            char* copia = malloc(strlen(proc->instrucciones[pc]) + 1);
            if (copia == NULL) {
                log_error(logger, "PID: %u - Error de memoria al copiar instrucción", pid);
                return NULL;
            }
            strcpy(copia, proc->instrucciones[pc]);
            return copia;
        }
    }
    
    log_error(logger, "PID: %u - Proceso no encontrado en memoria", pid);
    return NULL;
}
 
// ============================================================================
// MANEJO DE PETICIONES DE CPU
// ============================================================================
 
void atender_cpu(int client_fd) {
    log_info(logger, "Thread de CPU iniciado");
    
    while (1) {
        int cod_op = recibir_operacion(client_fd);
        
        if (cod_op == -1) {
            log_info(logger, "CPU desconectada");
            break;
        }
        
        switch(cod_op) {
            case PEDIR_INSTRUCCION: {
                int tamanio_buffer = 0;
                void* buffer = recibir_buffer(&tamanio_buffer, client_fd);
                if (buffer == NULL) break;

                int desplazamiento = 0;

                int tam_pid = 0;
                memcpy(&tam_pid, buffer + desplazamiento, sizeof(int));
                desplazamiento += sizeof(int);
                uint32_t pid = 0;
                memcpy(&pid, buffer + desplazamiento, tam_pid);
                desplazamiento += tam_pid;

                int tam_pc = 0;
                memcpy(&tam_pc, buffer + desplazamiento, sizeof(int));
                desplazamiento += sizeof(int);
                int pc = 0;
                memcpy(&pc, buffer + desplazamiento, tam_pc);

                free(buffer);

                char* instruccion = obtener_instruccion(pid, pc);

                if (instruccion == NULL) {
                    log_warning(logger, "PID: %u - PC: %d - Instrucción no encontrada, enviando EXIT", pid, pc);
                    instruccion = malloc(5);
                    strcpy(instruccion, "EXIT");
                }

                log_info(logger, "## PID: %u - Obtener instrucción: %d - Instrucción: %s", pid, pc, instruccion);

                t_paquete* respuesta = crear_paquete(RESPUESTA_INSTRUCCION);
                //agregar_int_a_paquete(respuesta, (int)strlen(instruccion));
                agregar_a_paquete(respuesta, instruccion, strlen(instruccion));
                enviar_paquete(respuesta, client_fd);
                eliminar_paquete(respuesta);
                free(instruccion);
                break;
            }

            case OPERACION_IO: {
                // Por ahora devolvemos un valor fijo de espacio libre
                int espacio_libre = 1024;  // mock
                t_paquete* respuesta = crear_paquete(MENSAJE);
                agregar_int_a_paquete(respuesta, espacio_libre);
                enviar_paquete(respuesta, client_fd);
                eliminar_paquete(respuesta);
                log_info(logger, "## Espacio libre reportado: %d", espacio_libre);
                break;
            }

            case SYSCALL_REQUEST: {
                // CPU pide leer/escribir memoria
                int tamanio_buffer = 0;
                void* buffer = recibir_buffer(&tamanio_buffer, client_fd);
                if (buffer == NULL) break;

                // Por ahora no procesamos nada, solo devolvemos OK
                t_paquete* respuesta = crear_paquete(MENSAJE);
                char* ok = "OK";
                agregar_a_paquete(respuesta, ok, strlen(ok) + 1);
                enviar_paquete(respuesta, client_fd);
                eliminar_paquete(respuesta);
                free(buffer);

                log_info(logger, "## Lectura/Escritura de memoria contestada con OK (mock)");
                break;
            }

            default:
                log_warning(logger, "CPU envió operación desconocida: %d", cod_op);
                break;
        }
    }
}
 
// ============================================================================
// MANEJO DE CONEXIONES
// ============================================================================
 
void* atender_cliente(void* arg) {
    int client_fd = *(int*)arg;
    free(arg);
 
    t_tipo_modulo tipo;
    char identificador[64] = {0};
 
    if (recibir_handshake(client_fd, &tipo, identificador, sizeof(identificador)) == -1) {
        log_error(logger, "Error al recibir handshake");
        liberar_conexion(client_fd);
        return NULL;
    }
 
    switch (tipo) {
        case MODULO_KERNEL_SCHEDULER: {
    log_info(logger, "## Kernel Scheduler Conectado - FD del socket: %d", client_fd);
    
    // Esperar mensajes del KS (por ahora solo REGISTRAR_PROCESO)
    while (1) {
        int cod_op = recibir_operacion(client_fd);
        if (cod_op == -1) {
            log_info(logger, "Kernel Scheduler desconectado");
            break;
        }
        
        if (cod_op == REGISTRAR_PROCESO) {
    int tamanio_buffer = 0;
    void* buffer = recibir_buffer(&tamanio_buffer, client_fd);
    if (buffer == NULL) break;

    int desplazamiento = 0;

    // Leer PID: primero el tamaño del campo, luego el valor
    int tam_pid = 0;
    memcpy(&tam_pid, buffer + desplazamiento, sizeof(int));
    desplazamiento += sizeof(int);
    uint32_t pid = 0;
    memcpy(&pid, buffer + desplazamiento, tam_pid);
    desplazamiento += tam_pid;

    // Leer path: primero el tamaño del campo, luego el string
    int tam_path = 0;
    memcpy(&tam_path, buffer + desplazamiento, sizeof(int));
    desplazamiento += sizeof(int);
    char* path = malloc(tam_path + 1);
    memcpy(path, buffer + desplazamiento, tam_path);
    path[tam_path] = '\0';

    log_debug(logger, "REGISTRAR_PROCESO - PID: %u - Path: '%s'", pid, path);

    char* ruta_base = config_get_string_value(config_global, "SCRIPTS_BASEPATH");
    char ruta_completa[512];
    if (path[0] == '/') {
        snprintf(ruta_completa, sizeof(ruta_completa), "%s", path);
    } else {
        snprintf(ruta_completa, sizeof(ruta_completa), "%s/%s", ruta_base, path);
    }

    registrar_proceso(pid, ruta_completa);
    free(path);
    free(buffer);
}
    }
    break;
}
        
        case MODULO_CPU: {
            log_info(logger, "## CPU %s Conectada", identificador);
            atender_cpu(client_fd);
    break;
}
        
        case MODULO_MEMORY_STICK: {
            log_info(logger, "## Memory Stick de %s bytes Conectada", identificador);
            char buf;
            while (recv(client_fd, &buf, 1, 0) > 0);
            break;
        }
        
        case MODULO_SWAP: {
            log_info(logger, "## SWAP Conectado");
            char buf;
            while (recv(client_fd, &buf, 1, 0) > 0);
            break;
        }
        
        default: {
            log_warning(logger, "Módulo desconocido conectado: %s", nombre_modulo(tipo));
            break;
        }
    }
 
    liberar_conexion(client_fd);
    return NULL;
}
 
// ============================================================================
// MAIN
// ============================================================================
 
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
 
    logger = log_create("kernel_memory.log", "KERNEL_MEMORY", true,
                         log_level_from_string(config_get_string_value(config, "LOG_LEVEL")));
 
    if (logger == NULL) {
        fprintf(stderr, "Error al crear logger\n");
        config_destroy(config);
        return EXIT_FAILURE;
    }
 
    lista_procesos = list_create();
    if (lista_procesos == NULL) {
        log_error(logger, "Error al crear lista de procesos");
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }
 
    char* puerto = config_get_string_value(config, "PUERTO_ESCUCHA");
    if (puerto == NULL) {
        log_error(logger, "PUERTO_ESCUCHA no definido en configuración");
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }
 
    int server_fd = iniciar_servidor(logger, puerto);
    if (server_fd == -1) {
        log_error(logger, "No se pudo iniciar el servidor");
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }
 
    log_info(logger, "Kernel Memory listo - Escuchando en puerto %s", puerto);
 
    while (1) {
        int client_fd = esperar_cliente(logger, server_fd);
        if (client_fd == -1) {
            continue;
        }
 
        int* fd_ptr = malloc(sizeof(int));
        if (fd_ptr == NULL) {
            log_error(logger, "Error de memoria al crear fd_ptr");
            liberar_conexion(client_fd);
            continue;
        }
        
        *fd_ptr = client_fd;
 
        pthread_t thread;
        if (pthread_create(&thread, NULL, atender_cliente, fd_ptr) != 0) {
            log_error(logger, "Error al crear thread para cliente");
            free(fd_ptr);
            liberar_conexion(client_fd);
            continue;
        }
        
        pthread_detach(thread);
    }
 
    config_destroy(config);
    log_destroy(logger);
    return EXIT_SUCCESS;
}
 
// ============================================================================
// FIN DEL ARCHIVO
// ============================================================================