/*
 * pipe.h — Tubo + select() con mutex interno (recurso en disputa S0–S2).
 *
 * Qué hace: declara pipe circular, máscaras fd y rtos_select() que toma
 * el mutex, ejecuta crítica de critical_us y lo suelta. Es la compresión
 * declarada de pipeWrite/select de Reeves: ambas puntas usan el mismo
 * mutex interno, de ahí la inversión.
 *
 * Cobertura S0–S3:
 * - S0/S1/S2: asi_met y bc_dist pasan el MISMO mutex → contención real.
 * - S3: cada uno recibe mutex distinto → sin WAIT, espera 0 ms.
 * - pipe_write_selected() mide DIST_REQ/GOT/CS y respeta generación reset.
 */
#ifndef PIPE_H // Guarda de inclusión
#define PIPE_H // Marca PIPE_H incluido

#include <stdint.h> // uint8_t, uint32_t, uint64_t
#include "sem.h" // sem_t para el mutex interno

#define PIPE_SIZE 4096 // Capacidad del buffer circular (sobrada para 64 B)

typedef struct { // Conjunto de descriptores estilo select()
    uint32_t bits; // Un bit por pipe (solo hay 1 pipe real)
} rtos_fd_set; // Tipo fd_set simplificado

#define RTOS_FD_ZERO(s) ((s)->bits = 0u) // Limpia el conjunto
#define RTOS_FD_SET(fd, s) ((s)->bits |= (1u << (fd))) // Marca fd como listo
#define RTOS_FD_ISSET(fd, s) (((s)->bits >> (fd)) & 1u) // Consulta si fd está listo

typedef struct { // Tubo circular de 1 productor (bc_dist) 1 consumidor (asi_met)
    int id; // Índice en pipe_pool (0)
    uint8_t buf[PIPE_SIZE]; // Almacén de bytes
    int head; // Dónde lee asi_met
    int tail; // Dónde escribe bc_dist
    int count; // Bytes ocupados (0=vacío, PIPE_SIZE=lleno)
} pipe_t; // Tipo pipe

pipe_t *pipe_create(void); // Reserva e inicializa un pipe vacío
int pipe_write(pipe_t *p, const void *data, int len); // Copia bytes (sin mutex)
int pipe_write_selected(pipe_t *p, sem_t *mutex, const void *data, int len, int job); // Escritura de bc_dist BAJO mutex + traza por job
int pipe_read(pipe_t *p, void *data, int len); // Lee bytes que dejó bc_dist
int pipe_has_data(const pipe_t *p); // 1 si hay algo para select-lectura
int pipe_has_space(const pipe_t *p); // 1 si cabe algo para select-escritura
int rtos_select(sem_t *mutex, pipe_t *p, int nfds, // select() de ASI/MET bajo mutex
                rtos_fd_set *readfds, rtos_fd_set *writefds, // Conjuntos de interés/resultado
                uint64_t timeout_us, uint64_t critical_us); // Timeout y duración crítica
void pipe_global_reset(void); // Vacía pool entre escenarios

#endif // Fin guarda PIPE_H
