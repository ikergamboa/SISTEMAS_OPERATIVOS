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

pid_t pid_recepcion, pid_taller;

int tiempo_aleatorio(int min, int max) {
    return rand() % (max - min + 1) + min;
}

void* diagnostico(void* arg) {
    printf("[Hilo Diagnóstico] Comienzo mi ejecución...\n");

    printf("[Hilo Diagnóstico] Diagnosticando vehículo %s...\n", (char *)arg);
    sleep(tiempo_aleatorio(2, 4));
    printf("[Hilo Diagnóstico] Vehículo %s diagnosticado. Enviando a reparación...\n", (char *)arg);


}

void* reparacion(void* arg) {
    printf("[Hilo Reparación] Comienzo mi ejecución...\n");

    printf("[Hilo Reparación] Reparando vehículo %s...\n", (char *)arg);
    sleep(tiempo_aleatorio(4, 9));
    printf("[Hilo Reparación] Vehículo %s reparado. Enviando a control de calidad...\n", (char *)arg);


}

void* control_calidad(void* arg) {
    printf("[Hilo Control de Calidad] Comienzo mi ejecución...\n");

    printf("[Hilo Control de Calidad] Revisando vehículo %s...\n", (char *)arg);
    sleep(tiempo_aleatorio(1, 3));
    printf("[Hilo Control de Calidad] Vehículo %s revisado. Notificando a recepción...\n", (char *)arg);

}

int main(int argc, char* argv[]) {

    pid_recepcion = fork();

    if (pid_recepcion != 0) {
        pid_taller = fork();
        if (pid_taller != 0) {
            /* Proceso padre */

            printf("[Proceso Padre] Esperando a que terminen mis hijos...\n");


            printf("[Proceso Padre] Ejecución finalizada.\n");
        } else {
            /* Proceso Taller */
            printf("[Proceso Taller] Comienzo mi ejecución...\n");

            while(1) {

            }
        }
    } else {
        /* Proceso Recepción */
        printf("[Proceso Recepción] Comienzo mi ejecución...\n");
        int num_vehiculo = 0;

        while (1) {

            sleep(tiempo_aleatorio(5, 12));
            printf("[Proceso Recepción] Recibido vehículo nº %d. Enviando al taller...\n", num_vehiculo);


            num_vehiculo++;

        }
    }

    exit(0);
}
