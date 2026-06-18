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
#include <estructuras.h>
#include <algoritmos.h>

t_log* logger;
t_config* config_global;

// Memoria fisica simulada: un bloque flat de bytes.
// En el futuro se reemplaza por almacenamiento real en Memory Stick.

uint32_t memoria_total_conectada = 0; // Nos va a servir para calcular las bases
pthread_mutex_t mutex_huecos = PTHREAD_MUTEX_INITIALIZER;


t_list* lista_huecos_libres = NULL;
t_list* lista_procesos = NULL;
pthread_mutex_t mutex_lista_procesos = PTHREAD_MUTEX_INITIALIZER;
 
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

static t_proceso* buscar_proceso(uint32_t pid){
    for (int i = 0; i < list_size(lista_procesos); i++){
        t_proceso* proc = (t_proceso*)list_get(lista_procesos, i);
        if (proc->pid == pid) return proc;
    }

    return NULL;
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
    memset(&nuevo_proceso->contexto, 0, sizeof(t_registros_cpu));


    pthread_mutex_lock(&mutex_lista_procesos);
    list_add(lista_procesos, nuevo_proceso);
    pthread_mutex_unlock(&mutex_lista_procesos);
    
    log_info(logger, "## PID: %u - Proceso Creado", pid);
}
 
char* obtener_instruccion(uint32_t pid, int pc) {
    if (lista_procesos == NULL) {
        log_error(logger, "PID: %u - Lista de procesos vacía", pid);
        return NULL;
    }
    
    pthread_mutex_lock(&mutex_lista_procesos);
    t_proceso* proc = buscar_proceso(pid);
    if (proc == NULL) {
        pthread_mutex_unlock(&mutex_lista_procesos);
        log_error(logger, "PID: %u - Proceso no encontrado en memoria", pid);
        return NULL;
    }
    
    if (pc < 0 || pc >= proc->num_instrucciones) {
        pthread_mutex_unlock(&mutex_lista_procesos);
        log_warning(logger, "PID: %u - PC: %d fuera de rango (máximo: %d)",
                    pid, pc, proc->num_instrucciones - 1);
        return NULL;
    }

    char* copia = malloc(strlen(proc->instrucciones[pc]) + 1);
    if (copia != NULL) strcpy(copia, proc->instrucciones[pc]);
    pthread_mutex_unlock(&mutex_lista_procesos);

    if (copia == NULL) log_error(logger, "PID: %u - Error de memoria al copiar instrucción", pid);
    return copia;
}
 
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
                agregar_a_paquete(respuesta, instruccion, strlen(instruccion));
                enviar_paquete(respuesta, client_fd);
                eliminar_paquete(respuesta);
                free(instruccion);
                break;
            }

            case OPERACION_IO: {
                int espacio_libre = 1024;
                t_paquete* respuesta = crear_paquete(MENSAJE);
                agregar_int_a_paquete(respuesta, espacio_libre);
                enviar_paquete(respuesta, client_fd);
                eliminar_paquete(respuesta);
                log_info(logger, "## Espacio libre reportado: %d", espacio_libre);
                break;
            }

            case SYSCALL_REQUEST: {
                int tamanio_buffer = 0;
                void* buffer = recibir_buffer(&tamanio_buffer, client_fd);
                if (buffer == NULL) break;

                t_paquete* respuesta = crear_paquete(MENSAJE);
                char* ok = "OK";
                agregar_a_paquete(respuesta, ok, strlen(ok) + 1);
                enviar_paquete(respuesta, client_fd);
                eliminar_paquete(respuesta);
                free(buffer);

                log_info(logger, "## Lectura/Escritura respondida con OK");
                break;
            }

            case PEDIR_CONTEXTO: {
                int tamanio_buffer = 0;
                void* buffer = recibir_buffer(&tamanio_buffer, client_fd);
                if (buffer == NULL) break;

                int desplazamiento = 0;
                int tam_pid = 0;
                memcpy(&tam_pid, buffer + desplazamiento, sizeof(int));
                desplazamiento += sizeof(int);
                uint32_t pid = 0;
                memcpy(&pid, buffer + desplazamiento, tam_pid);
                free(buffer);

                pthread_mutex_lock(&mutex_lista_procesos);
                t_proceso* proc = buscar_proceso(pid);
                if (proc == NULL) {
                    pthread_mutex_unlock(&mutex_lista_procesos);
                    log_error(logger, "PEDIR_CONTEXTO - PID: %u no encontrado", pid);
                    break;
                }
                t_registros_cpu contexto_copia = proc->contexto;
                pthread_mutex_unlock(&mutex_lista_procesos);

                // Por ahora no hay segmentos

                //descomentar cuando se implemente mem alloc
                //int num_segmentos = 0;
                int segment_max_size_val = config_get_int_value(config_global, "SEGMENT_MAX_SIZE");

                // Segmento de prueba: segmento 0, base 0, limite 1024
                int num_segmentos_prueba = 1;
                t_segmento seg_prueba = { .id = 0, .base = 0, .limite = 1024 };

                t_paquete* respuesta = crear_paquete(PEDIR_CONTEXTO);
                agregar_a_paquete(respuesta, &contexto_copia, sizeof(t_registros_cpu));
                //agregar_int_a_paquete(respuesta, num_segmentos);
                agregar_int_a_paquete(respuesta, num_segmentos_prueba);
                agregar_int_a_paquete(respuesta, segment_max_size_val);
                agregar_a_paquete(respuesta, &seg_prueba, sizeof(t_segmento));
                enviar_paquete(respuesta, client_fd);
                eliminar_paquete(respuesta);

                log_debug(logger, "## PID: %u - Contexto enviado (PC: %u, seg_max: %d)", pid, contexto_copia.PC, segment_max_size_val);
                break;
            }

            case ACTUALIZAR_CONTEXTO: {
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

                int tam_ctx = 0;
                memcpy(&tam_ctx, buffer + desplazamiento, sizeof(int));
                desplazamiento += sizeof(int);
                t_registros_cpu nuevo_contexto;
                memcpy(&nuevo_contexto, buffer + desplazamiento, sizeof(t_registros_cpu));
                free(buffer);

                pthread_mutex_lock(&mutex_lista_procesos);
                t_proceso* proc = buscar_proceso(pid);
                if (proc != NULL) {
                    proc->contexto = nuevo_contexto;
                    log_debug(logger, "## PID: %u - Contexto actualizado (PC: %u)", pid, nuevo_contexto.PC);
                } else {
                    log_error(logger, "ACTUALIZAR_CONTEXTO - PID: %u no encontrado", pid);
                }
                pthread_mutex_unlock(&mutex_lista_procesos);
                break;
            }
/* LA LECTURA Y ESCRITURA DE LA MEMORIA DESDE EL CPU SE HACE DIRECTAMENTE AL MS (LUCAS)
            case LEER_MEMORIA: {
                int tamanio_buffer = 0;
                void* buffer = recibir_buffer(&tamanio_buffer, client_fd);
                if (buffer == NULL) break;

                int desp = 0;
                int tam_pid = 0;
                memcpy(&tam_pid, buffer + desp, sizeof(int)); desp += sizeof(int);
                uint32_t pid = 0;
                memcpy(&pid, buffer + desp, tam_pid); desp += tam_pid;

                int tam_dir = 0;
                memcpy(&tam_dir, buffer + desp, sizeof(int)); desp += sizeof(int);
                uint32_t dir_fisica = 0;
                memcpy(&dir_fisica, buffer + desp, tam_dir); desp += tam_dir;

                int tam_size = 0;
                memcpy(&tam_size, buffer + desp, sizeof(int)); desp += sizeof(int);
                uint32_t tamanio = 0;
                memcpy(&tamanio, buffer + desp, tam_size);
                free(buffer);

                if (dir_fisica + tamanio > MEMORIA_FISICA_SIZE) {
                    log_error(logger, "LEER_MEMORIA - PID: %u - dir_fisica %u fuera de rango", pid, dir_fisica);
                    tamanio = 0;
                }

                log_info(logger, "## PID: %u - Leer Memoria - Dir. Física: %u - Tamaño: %u", pid, dir_fisica, tamanio);

                t_paquete* respuesta = crear_paquete(LEER_MEMORIA);
                agregar_a_paquete(respuesta, memoria_fisica + dir_fisica, tamanio);
                enviar_paquete(respuesta, client_fd);
                eliminar_paquete(respuesta);
                break;
            }

            case ESCRIBIR_MEMORIA: {
                int tamanio_buffer = 0;
                void* buffer = recibir_buffer(&tamanio_buffer, client_fd);
                if (buffer == NULL) break;

                int desp = 0;
                int tam_pid = 0;
                memcpy(&tam_pid, buffer + desp, sizeof(int)); desp += sizeof(int);
                uint32_t pid = 0;
                memcpy(&pid, buffer + desp, tam_pid); desp += tam_pid;

                int tam_dir = 0;
                memcpy(&tam_dir, buffer + desp, sizeof(int)); desp += sizeof(int);
                uint32_t dir_fisica = 0;
                memcpy(&dir_fisica, buffer + desp, tam_dir); desp += tam_dir;

                int tam_size = 0;
                memcpy(&tam_size, buffer + desp, sizeof(int)); desp += sizeof(int);
                uint32_t tamanio = 0;
                memcpy(&tamanio, buffer + desp, tam_size); desp += tam_size;

                int tam_datos = 0;
                memcpy(&tam_datos, buffer + desp, sizeof(int)); desp += sizeof(int);

                if (dir_fisica + tamanio <= MEMORIA_FISICA_SIZE && tam_datos >= (int)tamanio) {
                    memcpy(memoria_fisica + dir_fisica, buffer + desp, tamanio);
                } else {
                    log_error(logger, "ESCRIBIR_MEMORIA - PID: %u - dir_fisica %u fuera de rango o datos insuficientes", pid, dir_fisica);
                }
                free(buffer);

                log_info(logger, "## PID: %u - Escribir Memoria - Dir. Física: %u - Tamaño: %u", pid, dir_fisica, tamanio);

                t_paquete* respuesta = crear_paquete(ESCRIBIR_MEMORIA);
                agregar_int_a_paquete(respuesta, 0);  // ACK
                enviar_paquete(respuesta, client_fd);
                eliminar_paquete(respuesta);
                break;
            }
*/
            default:
                log_warning(logger, "CPU envió operación desconocida: %d", cod_op);
                break;
        }
    }
}
 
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
            uint32_t tamanio_stick = (uint32_t)atoi(identificador);

            // Calculamos dónde arranca este nuevo stick en nuestra "memoria plana"
            pthread_mutex_lock(&mutex_huecos);
            
            uint32_t base_asignada = memoria_total_conectada;
            memoria_total_conectada += tamanio_stick;

            // Creamos el hueco libre gigante que representa a este stick
            t_hueco_libre* nuevo_hueco = malloc(sizeof(t_hueco_libre));
            nuevo_hueco->base = base_asignada;
            nuevo_hueco->tamanio = tamanio_stick;

            // Lo metemos en la lista global
            list_add(lista_huecos_libres, nuevo_hueco);
            
            pthread_mutex_unlock(&mutex_huecos);

            log_info(logger, "## Memory Stick Conectado - Base asignada: %u - Tamaño: %u", base_asignada, tamanio_stick);
            log_info(logger, "## Memory Stick de %s bytes Conectada", identificador);

            // --- INICIO DEL TEST DE ESCRITURA ---
            log_info(logger, "[TEST] Iniciando prueba de escritura hacia el Memory Stick...");

            uint32_t dir_fisica_test = 0; 
            char* texto_test = "HOLA_MEMORIA";
            uint32_t tamanio_test = strlen(texto_test) + 1; // +1 para el caracter nulo \0

            // OJO ACÁ: Usá el enum que tengas definido en tu protocol.h (ej: ESCRIBIR_MEMORIA o ESCRITURA_MEMORIA)
            t_paquete* paquete_test = crear_paquete(ESCRIBIR_MEMORIA); 
            
            agregar_a_paquete(paquete_test, &dir_fisica_test, sizeof(uint32_t));
            agregar_a_paquete(paquete_test, &tamanio_test, sizeof(uint32_t));
            agregar_a_paquete(paquete_test, texto_test, tamanio_test);

            enviar_paquete(paquete_test, client_fd);
            eliminar_paquete(paquete_test);

            log_info(logger, "[TEST] Paquete enviado. Esperando el retardo del Memory Stick...");

            // Esperamos el ACK (la confirmación)
            int respuesta_ms = recibir_operacion(client_fd);

            // OJO ACÁ 2: Usá el enum de confirmación que devuelva tu Memory Stick (ej: OK o MENSAJE)
            if (respuesta_ms == IO_FINALIZADA) { 
                t_list* paquete_ok = recibir_paquete(client_fd);
                list_destroy_and_destroy_elements(paquete_ok, free);
                log_info(logger, "[TEST] ¡Éxito total! El Memory Stick confirmó la escritura.");
            } else {
                log_error(logger, "[TEST] Falló. El Memory Stick contestó con el código: %d", respuesta_ms);
            }
            // --- FIN DEL TEST ---
            // ... (Acá termina tu test de escritura y te tira el éxito) ...

            // --- INICIO DEL TEST DE LECTURA ---
            log_info(logger, "[TEST] Iniciando prueba de lectura... Pidiendo los datos de vuelta.");

            t_paquete* paquete_lectura = crear_paquete(LEER_MEMORIA);
            // Pedimos leer en la misma dirección y con el mismo tamaño que escribimos antes
            agregar_a_paquete(paquete_lectura, &dir_fisica_test, sizeof(uint32_t));
            agregar_a_paquete(paquete_lectura, &tamanio_test, sizeof(uint32_t));

            enviar_paquete(paquete_lectura, client_fd);
            eliminar_paquete(paquete_lectura);

            // Esperamos la respuesta con los datos
            int cod_op_lectura = recibir_operacion(client_fd);

            if (cod_op_lectura == IO_FINALIZADA) { // O el enum que hayas usado en el Memory Stick para responder
                t_list* paquete_respuesta = recibir_paquete(client_fd);
                
                // Extraemos el string que nos mandó el Memory Stick
                char* texto_recibido = (char*)list_get(paquete_respuesta, 0);

                log_info(logger, "[TEST] ¡Magia pura! El Memory Stick nos devolvió este texto: %s", texto_recibido);

                list_destroy_and_destroy_elements(paquete_respuesta, free);
            } else {
                log_error(logger, "[TEST] Falló la lectura. Código recibido: %d", cod_op_lectura);
            }
            // --- FIN DEL TEST DE LECTURA ---

            // Mantenemos la conexión abierta para que no se muera el hilo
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

    char* algoritmo_str = config_get_string_value(config_global, "ALLOCATION_STRATEGY");
    inicializar_algoritmo(algoritmo_str);
 
    lista_procesos = list_create();
    if (lista_procesos == NULL) {
        log_error(logger, "Error al crear lista de procesos");
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }
 
    lista_huecos_libres = list_create();
    if (lista_huecos_libres == NULL) {
        log_error(logger, "Error al crear lista de huecos libres");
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