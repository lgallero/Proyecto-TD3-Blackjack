// Cliente TCP del juego.
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "protocol.h"
#include "ui.h"

static volatile sig_atomic_t terminar = 0;
static void detener(int senal)
{
    (void)senal;
    terminar = 1;
}

int main(int argc, char **argv)
{
    int sock_tcp, puerto = PUERTO_PREDETERMINADO, retorno, tecla;
    int fallo = 0, registrado = 0;
    struct hostent *servidor;
    struct sockaddr_in servidor_addr;
    struct timeval tv;
    fd_set readfds;
    Receptor receptor = {{0}, 0};
    char linea[TAM_LINEA], mensaje[TAM_LINEA], motivo[160] = "Conexion cerrada.";

    if (argc != 3 && argc != 4)
    {
        fprintf(stderr,
                "Uso: %s servidor nombre [puerto]\nNombre: 1 a 31 letras ASCII, numeros, guion o "
                "guion bajo.\n",
                argv[0]);
        return EXIT_FAILURE;
    }
    if (!nombre_valido(argv[2]))
    {
        fprintf(stderr, "Nombre invalido: usa de 1 a 31 letras, numeros, guion o guion bajo.\n");
        return EXIT_FAILURE;
    }
    if (argc == 4)
    {
        puerto = puerto_valido(argv[3]);
        if (puerto == -1)
        {
            fprintf(stderr, "Puerto invalido.\n");
            return EXIT_FAILURE;
        }
    }
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
    {
        fprintf(stderr, "El cliente ncurses necesita una terminal interactiva.\n");
        return EXIT_FAILURE;
    }
    // Buscar la IP del servidor.
    servidor = gethostbyname(argv[1]);
    if (servidor == NULL)
    {
        fprintf(stderr, "No se pudo resolver el servidor: %s\n", argv[1]);
        return EXIT_FAILURE;
    }
    // Crear el socket para conectar con el servidor.
    sock_tcp = socket(AF_INET, SOCK_STREAM, 0);
    if (sock_tcp == -1)
    {
        perror("socket");
        return EXIT_FAILURE;
    }
    if (sock_tcp >= FD_SETSIZE)
    {
        close(sock_tcp);
        return EXIT_FAILURE;
    }
    memset(&servidor_addr, 0, sizeof(servidor_addr));
    servidor_addr.sin_family = AF_INET;
    servidor_addr.sin_port = htons((unsigned short)puerto);
    memcpy(&servidor_addr.sin_addr, servidor->h_addr_list[0], sizeof(servidor_addr.sin_addr));
    // Conectar con el servidor.
    if (connect(sock_tcp, (struct sockaddr *)&servidor_addr, sizeof(servidor_addr)) == -1)
    {
        perror("connect");
        close(sock_tcp);
        return EXIT_FAILURE;
    }
    if (signal(SIGINT, detener) == SIG_ERR || signal(SIGTERM, detener) == SIG_ERR)
    {
        perror("signal");
        close(sock_tcp);
        return EXIT_FAILURE;
    }
    if (ui_iniciar(argv[2]) == -1)
    {
        close(sock_tcp);
        return EXIT_FAILURE;
    }
    snprintf(mensaje, sizeof(mensaje), "UNIRSE %s\n", argv[2]);
    fallo = enviar_todo(sock_tcp, mensaje) < 0;
    while (!terminar && !fallo)
    {
        FD_ZERO(&readfds);
        FD_SET(sock_tcp, &readfds);
        FD_SET(STDIN_FILENO, &readfds);
        tv.tv_sec = 0;
        tv.tv_usec = 200000;
        ui_dibujar();
        retorno = select(sock_tcp + 1, &readfds, NULL, NULL, &tv);
        if (retorno < 0)
        {
            if (errno == EINTR) continue;
            fallo = 1;
            break;
        }

        // PADRE A CLIENTE 
        if (FD_ISSET(sock_tcp, &readfds))
        {
            retorno = recibir_linea(sock_tcp, &receptor, linea);
            if (retorno <= 0)
            {
                fallo = retorno < 0;
                break;
            }
            if (retorno == 1)
            {
                ui_recibir(linea);

                if (strncmp(linea, "BIENVENIDO ", 11) == 0){
                    registrado = 1;
                }
                    
                if (!registrado && strncmp(linea, "ERROR ", 6) == 0)
                {
                    snprintf(motivo, sizeof(motivo), "Registro rechazado: %.130s", linea + 6);
                    fallo = 1;
                }

                if (strcmp(linea, "SERVIDOR_LLENO") == 0)
                {
                    strcpy(motivo, "La mesa esta llena.");
                    fallo = 1;
                }

                if (strcmp(linea, "SERVIDOR_CERRADO") == 0)
                {
                    strcpy(motivo, "El master cerro el servidor.");
                    break;
                }
            }
        }

        // CLIENTE A PADRE
        tecla = ui_tecla();
        const char *comando = NULL;
        switch (tecla)
        {
            case 'i': case 'I': comando = "INICIAR\n"; break;
            case 'h': case 'H': comando = "PEDIR\n"; break;
            case 's': case 'S': comando = "PLANTARSE\n"; break;
            case 'q': case 'Q':
                comando = "SALIR\n";
                strcpy(motivo, "Saliste de la mesa.");
                terminar = 1;
                break;
        }
        if (comando && enviar_todo(sock_tcp, comando) < 0)
        {
            strcpy(motivo, "No se pudo enviar al servidor.");
            fallo = 1;
        }
    }
    ui_finalizar();
    close(sock_tcp);
    printf("%s\n", motivo);
    if (fallo)
    {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
