#include <stdlib.h>
#include <IoManager.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <sys/socket.h>
#include <commons/log.h>
#include <commons/config.h>
#include <utils/sockets.h>
#include <utils/protocol.h>
#include <utils/utils.h>
#include <errno.h>

void interaccion_Io(t_log* logger, char* identificador, int client_fd){
    if (strcmp(identificador, "SLEEP") == 0) {
                log_info(logger, "Mandando petición de prueba a SLEEP...");
                
                t_paquete* peticion_sleep = crear_paquete(OPERACION_IO); 
                
                // Agregamos PID 0 y 5000 milisegundos (5 segundos)
                agregar_int_a_paquete(peticion_sleep, 0);
                agregar_int_a_paquete(peticion_sleep, 5000);
                
                enviar_paquete(peticion_sleep, client_fd);
                eliminar_paquete(peticion_sleep);
                
                
                int cod_op = recibir_operacion(client_fd);
                if (cod_op == IO_FINALIZADA) { 
                    log_info(logger, "¡El módulo SLEEP terminó su tarea y avisó al Kernel!");
                } else if (cod_op == -1) {
                    log_error(logger, "El módulo SLEEP se desconectó inesperadamente.");
                }
            } if(strcmp(identificador, "STDOUT") == 0)
            {
                log_info(logger, "Mandando petición de prueba a STDOUT...");
                
                t_paquete* peticion_stdout = crear_paquete(OPERACION_IO); 
                
                char* mensaje_prueba = "Hola Mundo desde el Kernel Scheduler!";
                
                agregar_int_a_paquete(peticion_stdout, 0); //PID
                agregar_string_a_paquete(peticion_stdout, mensaje_prueba);
                
                enviar_paquete(peticion_stdout, client_fd);
                eliminar_paquete(peticion_stdout);
                
                
                int cod_op = recibir_operacion(client_fd);
                if (cod_op == IO_FINALIZADA) { 
                    log_info(logger, "¡El módulo STDOUT terminó su tarea y avisó al Kernel!");
                } else if (cod_op == -1) {
                    log_error(logger, "El módulo STDOUT se desconectó inesperadamente.");
                }
            } 
            if(strcmp(identificador, "STDIN")==0){
                log_info(logger, "Pidiéndole a STDIN que lea 20 caracteres por teclado...");
                
                // 1. Le pedimos a STDIN que lea (PID 0, tamaño 20)
                t_paquete* peticion_stdin = crear_paquete(OPERACION_IO);
                agregar_int_a_paquete(peticion_stdin, 0); 
                agregar_int_a_paquete(peticion_stdin, 20); 
                enviar_paquete(peticion_stdin, client_fd);
                eliminar_paquete(peticion_stdin);
                
                // 2. Esperamos que STDIN nos devuelva el texto
                int cod_op = recibir_operacion(client_fd);
                if (cod_op == IO_FINALIZADA) { 
                    t_list* paquete_respuesta = recibir_paquete(client_fd);
                    
                    // Como el STDIN armó el paquete usando agregar_string_a_paquete,
                    // el string desempaquetado es el primer y único elemento de la lista
                    char* texto_recibido = (char*)list_get(paquete_respuesta, 0);
                    
                    log_info(logger, "El Kernel recibió de STDIN: '%s'", texto_recibido);
                    
                 /**  // 3. ¡EL CRUCE! Si STDOUT está conectado, se lo rebotamos
                    if (socket_stdout_global != -1) {
                        log_info(logger, "Reenviando el texto a STDOUT...");
                        t_paquete* peticion_stdout = crear_paquete(OPERACION_IO);
                        agregar_int_a_paquete(peticion_stdout, 0); // PID
                        agregar_string_a_paquete(peticion_stdout, texto_recibido);
                        
                        enviar_paquete(peticion_stdout, socket_stdout_global);
                        eliminar_paquete(peticion_stdout);
                        
                        // Esperamos la confirmación de STDOUT
                        int conf = recibir_operacion(socket_stdout_global);
                        if(conf == IO_FINALIZADA) {
                            log_info(logger, "¡ÉXITO TOTAL! STDOUT imprimió el mensaje.");
                        }
                    } else {
                        log_warning(logger, "STDOUT no estaba conectado para recibir el mensaje.");
                    }
                    
                    list_destroy_and_destroy_elements(paquete_respuesta, free);
                **/
                } else {
                    log_error(logger, "STDIN se desconectó mal.");
                }
            }
}