/*
 * Sistemas Operativos - Práctica grupal
 * Modelo B: simulación de un taller mecánico
 *
 * Autores: Iker Gamboa, Iñigo Zubiaguirre, Iker Morrondo,
 *          Josemaria Gonzalez y Juan Pablo Comella
 *
 * - Proceso Recepción: recibe coches y los manda al Taller por una
 *   cola de mensajes (máx. 10). Recibe el aviso de coche terminado
 *   (señal SIGUSR1) y lee su número de la memoria compartida.
 * - Proceso Taller: por cada coche lanza 3 hilos (diagnóstico,
 *   reparación y control de calidad). Dos semáforos hacen que
 *   trabajen siempre en ese orden.
 * - Proceso Padre: crea la cola y la memoria compartida, espera a
 *   sus hijos y, tras Ctrl+C (SIGINT), lo borra todo.
 *
 * Compilar: gcc -Wall -o taller taller.c -pthread -lrt
 * Ejecutar: ./taller   (Ctrl+C para terminar)
 */

#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <semaphore.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <stdbool.h>
#include <mqueue.h>
#include <string.h>
#include <sys/shm.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>

pid_t pid_recepcion, pid_taller;

#define NOMBRE_COLA  "/taller_cola"
#define NOMBRE_SHM   "/taller_shm"
#define MAX_MENSAJES 10
#define TAM_MENSAJE  32

mqd_t cola;          // cola de mensajes Recepción -> Taller
int *zona;           // memoria compartida: id del coche terminado

sem_t sem_diagnostico_hecho;   // lo libera Diagnóstico, lo espera Reparación
sem_t sem_reparacion_hecha;    // lo libera Reparación, lo espera Control de Calidad

volatile sig_atomic_t vehiculo_listo = 0;   // la pone a 1 la señal SIGUSR1

// Se ejecuta cuando llega SIGUSR1. Solo marca la bandera; el trabajo
// (leer la memoria y hacer printf) lo hace Recepción fuera del manejador.
void manejador_sigusr1(int sig) {
    vehiculo_listo = 1;
}
volatile sig_atomic_t terminar = 0;   // la pone a 1 Ctrl+C (SIGINT)

void manejador_sigint(int sig) {
    terminar = 1;
}
int tiempo_aleatorio(int min, int max) {
    return rand() % (max - min + 1) + min;
}

void* diagnostico(void* arg) {
    printf("[Hilo Diagnóstico] Comienzo mi ejecución...\n");

    printf("[Hilo Diagnóstico] Diagnosticando vehículo %s...\n", (char *)arg);
    sleep(tiempo_aleatorio(2, 4));
    printf("[Hilo Diagnóstico] Vehículo %s diagnosticado. Enviando a reparación...\n", (char *)arg);

    sem_post(&sem_diagnostico_hecho);   // aviso: diagnóstico terminado

    return NULL;
}

void* reparacion(void* arg) {
    printf("[Hilo Reparación] Comienzo mi ejecución...\n");

    sem_wait(&sem_diagnostico_hecho);   // espera a que acabe el diagnóstico

    printf("[Hilo Reparación] Reparando vehículo %s...\n", (char *)arg);
    sleep(tiempo_aleatorio(4, 9));
    printf("[Hilo Reparación] Vehículo %s reparado. Enviando a control de calidad...\n", (char *)arg);

    sem_post(&sem_reparacion_hecha);    // aviso: reparación terminada

    return NULL;
}

void* control_calidad(void* arg) {
    printf("[Hilo Control de Calidad] Comienzo mi ejecución...\n");

    sem_wait(&sem_reparacion_hecha);    // espera a que acabe la reparación

    printf("[Hilo Control de Calidad] Revisando vehículo %s...\n", (char *)arg);
    sleep(tiempo_aleatorio(1, 3));
    printf("[Hilo Control de Calidad] Vehículo %s revisado. Notificando a recepción...\n", (char *)arg);

    return NULL;
}

/* Crea la cola y la memoria compartida ANTES de los fork(),
   para que los dos hijos las hereden. */
void crear_recursos() {
    mq_unlink(NOMBRE_COLA);   // por si quedó algo de una ejecución anterior
    shm_unlink(NOMBRE_SHM);

    struct mq_attr attr;
    memset(&attr, 0, sizeof(attr));
    attr.mq_maxmsg  = MAX_MENSAJES;   // 10 huecos
    attr.mq_msgsize = TAM_MENSAJE;
    cola = mq_open(NOMBRE_COLA, O_CREAT | O_RDWR, 0600, &attr);
    if (cola == (mqd_t)-1) { perror("mq_open"); exit(1); }

    int fd = shm_open(NOMBRE_SHM, O_CREAT | O_RDWR, 0600);
    if (fd == -1) { perror("shm_open"); exit(1); }
    ftruncate(fd, sizeof(int));
    zona = mmap(NULL, sizeof(int), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (zona == MAP_FAILED) { perror("mmap"); exit(1); }
    close(fd);
}

/* Borra la cola y la memoria compartida (lo hace el padre al final). */
void destruir_recursos() {
    munmap(zona, sizeof(int));
    shm_unlink(NOMBRE_SHM);
    mq_close(cola);
    mq_unlink(NOMBRE_COLA);
    printf("[Proceso Padre] Recursos liberados.\n");
}

int main(int argc, char* argv[]) {

    crear_recursos();

    signal(SIGUSR1, manejador_sigusr1);   // los hijos lo heredan

    // Capturar Ctrl+C en los tres procesos (los hijos lo heredan).
    // Sin SA_RESTART: si un proceso está bloqueado (wait, mq_receive, sleep...)
    // la llamada se interrumpe y puede ver que tiene que terminar.
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = manejador_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);

    pid_recepcion = fork();

    if (pid_recepcion != 0) {
        pid_taller = fork();
        if (pid_taller != 0) {
            /* Proceso padre */

            printf("[Proceso Padre] Esperando a que terminen mis hijos...\n");

            // wait() se interrumpe con Ctrl+C, así que se repite
            // hasta que hayan terminado los dos hijos
            int hijos = 2;
            while (hijos > 0) {
                if (wait(NULL) > 0) hijos--;
                else if (errno != EINTR) break;
            }            

            destruir_recursos();

            printf("[Proceso Padre] Ejecución finalizada.\n");
        } else {
            /* Proceso Taller */
            printf("[Proceso Taller] Comienzo mi ejecución...\n");

            // Semáforos a 0: Reparación y Control de Calidad empiezan bloqueados
            sem_init(&sem_diagnostico_hecho, 0, 0);
            sem_init(&sem_reparacion_hecha, 0, 0);

            char vehiculo[TAM_MENSAJE];
            while (!terminar) {
                // Espera dormido (sin gastar CPU) a que llegue un coche por la cola
                if (mq_receive(cola, vehiculo, TAM_MENSAJE, NULL) == -1) continue;  // interrumpido por Ctrl+C
                printf("[Proceso Taller] Recibido vehículo %s. Empezando a trabajar...\n", vehiculo);

                // Lanza los tres hilos a la vez, pasándoles el número del coche
                pthread_t h_diag, h_rep, h_cal;
                pthread_create(&h_diag, NULL, diagnostico, vehiculo);
                pthread_create(&h_rep,  NULL, reparacion, vehiculo);
                pthread_create(&h_cal,  NULL, control_calidad, vehiculo);

                // Espera a que terminen los tres antes de coger el siguiente coche
                pthread_join(h_diag, NULL);
                pthread_join(h_rep,  NULL);
                pthread_join(h_cal,  NULL);

                if (terminar) break;   // Ctrl+C mientras trabajaba: no se avisa

                printf("[Proceso Taller] Vehículo %s terminado.\n", vehiculo);

                *zona = atoi(vehiculo);          // escribe el nº del coche en la memoria compartida
                kill(pid_recepcion, SIGUSR1);    // avisa a Recepción

       }

         printf("[Proceso Taller] Ctrl+C recibido. Cerrando el taller...\n");
         sem_destroy(&sem_diagnostico_hecho);
         sem_destroy(&sem_reparacion_hecha);
         mq_close(cola);
         munmap(zona, sizeof(int));

        }
    } else {
        /* Proceso Recepción */
        printf("[Proceso Recepción] Comienzo mi ejecución...\n");
        int num_vehiculo = 0;

        while (!terminar) {

            // Espera al siguiente coche. Si llega la señal, sleep se corta:
            // se atiende el aviso y se sigue durmiendo el tiempo que faltaba.
            unsigned int restante = tiempo_aleatorio(5, 12);
            while (restante > 0 && !terminar) {
                restante = sleep(restante);
                if (vehiculo_listo) {
                    vehiculo_listo = 0;
                    printf("[Proceso Recepción] Vehículo nº %d listo. Avisando al cliente.\n", *zona);
                }
            }
            if (terminar) break;

            printf("[Proceso Recepción] Recibido vehículo nº %d. Enviando al taller...\n", num_vehiculo);

            // Envía el número del coche al Taller por la cola.
            // Si la cola está llena (10 coches), mq_send se bloquea: el cliente espera.
            char mensaje[TAM_MENSAJE];
            snprintf(mensaje, sizeof(mensaje), "%d", num_vehiculo);
            mq_send(cola, mensaje, strlen(mensaje) + 1, 0);

            num_vehiculo++;
         }
            printf("[Proceso Recepción] Ctrl+C recibido. Cerrando recepción...\n");
            mq_close(cola);
            munmap(zona, sizeof(int));

        
    }

    exit(0);
}
