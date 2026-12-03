// Servidor con un proceso padre y un hijo por cliente.
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "blackjack.h"
#include "protocol.h"

#define COLA_CONEXIONES 10
// Tiempos de espera de select y del registro.
#define TIMEOUT_SELECT 1
#define TIMEOUT_REGISTRO 30

typedef struct
{
    int descriptor;
    int fallo;
    time_t ingreso;
    Receptor receptor;
} CanalHijo;

static CanalHijo canales[MAX_JUGADORES];
static fd_set conjunto_master; // Descriptores que el padre registra 
static volatile sig_atomic_t terminar = 0;

static void detener(int senal)
{
    (void)senal;
    terminar = 1;
}

static void handler_sigchild(int senal)
{
    int guardado = errno;
    pid_t pid;
    (void)senal;
    do
    {
        pid = waitpid(-1, NULL, WNOHANG);
    } while (pid > 0 || (pid == -1 && errno == EINTR));
    errno = guardado;
}

static void enviar_mensaje(int id, const char *mensaje)
{
    if (canales[id].fallo == 1)
    {
        return;
    }

    int resultado_envio = enviar_todo(canales[id].descriptor, mensaje);
    if (resultado_envio == -1)
    {
        canales[id].fallo = 1;
    }
}

// Enviar el mismo mensaje a todos los jugadores registrados.
static void difundir(const char *mensaje)
{
    int i;
    for (i = 0; i < MAX_JUGADORES; i++)
    {
        if (jugadores[i].conectado)
        {
            enviar_mensaje(i, mensaje);
        }
    }
}

// Enviar la mesa con las cartas que se pueden mostrar.
static void actualizar_mesa(int estado_anterior)
{
    int i;
    int ocultar = 0;
    int visibles = dealer.cantidad_cartas;
    const Carta *mano_visible = dealer.mano;
    char linea[TAM_LINEA];
    char cartas[128];

    // Termino la partida
    if (estado_anterior == RONDA_ACTIVA && estado_ronda == RONDA_TERMINADA)
    {
        difundir("TURNO_DEALER\n");
        for (i = 0; i < MAX_JUGADORES; i++)
        {
            if (jugadores[i].conectado && jugadores[i].participa)
            {
                snprintf(linea, sizeof(linea), "RESULTADO %s %s\n", jugadores[i].nombre, nombre_resultado(jugadores[i].resultado));
                difundir(linea);
            }
        }
        difundir("RONDA_FINALIZADA\n");
    }

    //Turno Actual
    if (estado_ronda == RONDA_ACTIVA)
    {
        snprintf(linea, sizeof(linea), "TURNO %s\n", jugadores[turno_actual].nombre);
        difundir(linea);

        ocultar = 1;
        if (dealer.cantidad_cartas > 0)
        {
            mano_visible = &dealer.mano[1];
            visibles = dealer.cantidad_cartas - 1;
        }
    }

    // ESTADO DEL DEALER
    snprintf(linea, sizeof(linea), "ESTADO %d %d %d\n", numero_ronda, estado_ronda, turno_actual);
    difundir(linea);
    texto_cartas(mano_visible, visibles, cartas, sizeof(cartas));
    snprintf(linea, sizeof(linea), "DEALER %d %d %s\n", calcular_puntaje(mano_visible, visibles),
             ocultar, cartas);
    difundir(linea);

    // MENSAJES PARA TODOS
    for (i = 0; i < MAX_JUGADORES; i++)
    {
        if (jugadores[i].conectado)
        {
            texto_cartas(jugadores[i].mano, jugadores[i].cantidad_cartas, cartas, sizeof(cartas));
            snprintf(linea, sizeof(linea), "JUGADOR %d %s %d %s %s %s\n", i,
                     nombre_estado(jugadores[i].estado),
                     calcular_puntaje(jugadores[i].mano, jugadores[i].cantidad_cartas),
                     jugadores[i].nombre, nombre_resultado(jugadores[i].resultado), cartas);
            difundir(linea);
        }
    }
    difundir("FIN_ESTADO\n");

    // MENSAJES PERSONALES 
    for (i = 0; i < MAX_JUGADORES; i++)
    {
        if (jugadores[i].conectado)
        {
            if (jugadores[i].estado == JUGADOR_ESPERANDO)
            {
                enviar_mensaje(i, "ESPERANDO\n");
            }
            else if (estado_ronda == RONDA_ACTIVA && turno_actual == i)
            {
                enviar_mensaje(i, "TU_TURNO\n");
            }
            else
            {
                enviar_mensaje(i, "ESPERAR\n");
            }
        }
    }
}

static void cerrar_canal(int id)
{
    char linea[TAM_LINEA];
    int anterior = estado_ronda;

    if (canales[id].descriptor < 0)
    {
        return;
    }
    FD_CLR(canales[id].descriptor, &conjunto_master);
    close(canales[id].descriptor);
    canales[id].descriptor = -1;

    if (jugadores[id].conectado)
    {
        snprintf(linea, sizeof(linea), "JUGADOR_DESCONECTADO %s\n", jugadores[id].nombre);
        desconectar_jugador(id);
        difundir(linea);
        actualizar_mesa(anterior);
    }
    printf("Master: canal %d cerrado.\n", id);
}

static void procesar_accion(int id, const char *accion)
{
    char linea[TAM_LINEA];
    int anterior, i;
    if (strcmp(accion, "SALIR") == 0)
    {
        enviar_mensaje(id, "HASTA_LUEGO\n");
        cerrar_canal(id);
        return;
    }

    // Registrar nuevo cliente 
    if (!jugadores[id].conectado)  
    {
        if (strncmp(accion, "UNIRSE ", 7) != 0 || !nombre_valido(accion + 7))
        {
            enviar_mensaje(id, "ERROR Usa UNIRSE y un nombre de 1 a 31 letras, numeros, guion o guion bajo.\n");
            return;
        }
        for (i = 0; i < MAX_JUGADORES; i++)
        {
            if (jugadores[i].conectado && (strcmp(jugadores[i].nombre, accion + 7) == 0))
            {
                enviar_mensaje(id, "ERROR Nombre en uso.\n");
                return;
            }
        }
        registrar_jugador(id, accion + 7);
        snprintf(linea, sizeof(linea), "BIENVENIDO %d\n", id);
        enviar_mensaje(id, linea);
        snprintf(linea, sizeof(linea), "JUGADOR_UNIDO %s\n", jugadores[id].nombre);
        difundir(linea);
        actualizar_mesa(estado_ronda);
        return;
    }

    if (strcmp(accion, "INICIAR") == 0)
    {
        if (iniciar_ronda() == -1)
        {
            enviar_mensaje(id, "ERROR Ya hay una ronda activa.\n");
            return;
        }
        difundir("RONDA_INICIADA\n");
        actualizar_mesa(RONDA_ACTIVA);
        return;
    }

    if (strcmp(accion, "PEDIR") != 0 && strcmp(accion, "PLANTARSE") != 0)
    {
        enviar_mensaje(id, "ERROR Comando desconocido. Usa INICIAR, PEDIR, PLANTARSE o SALIR.\n");
        return;
    }

    if (estado_ronda != RONDA_ACTIVA)
    {
        enviar_mensaje(id, "ERROR No hay una ronda activa.\n");
        return;
    }

    if (turno_actual != id)
    {
        enviar_mensaje(id, "NO_ES_TU_TURNO\n");
        return;
    }


    anterior = estado_ronda;
    if (strcmp(accion, "PEDIR") == 0)
    {
        if (pedir_carta(id) == -1)
        {
            enviar_mensaje(id, "ERROR No podes pedir otra carta con esta mano.\n");
            return;
        }
        snprintf(linea, sizeof(linea), "JUGADOR_PIDE %s\n", jugadores[id].nombre);
    }
    else
    {
        (void)plantarse(id);
        snprintf(linea, sizeof(linea), "JUGADOR_PLANTADO %s\n", jugadores[id].nombre);
    }
    difundir(linea);
    actualizar_mesa(anterior);
}

// Reenviar los datos entre el cliente y el padre.
static void puente_cliente(int cliente, int padre) // descriptores del padre y del hijo
{
    char datos[4096];
    fd_set lectura;
    int maximo = cliente;
    if (padre > maximo)
    {
        maximo = padre;
    }

    while (!terminar)
    {
        FD_ZERO(&lectura); // Limpio
        FD_SET(cliente, &lectura); 
        FD_SET(padre, &lectura);
        if (select(maximo + 1, &lectura, NULL, NULL, NULL) < 0) // detecto actividad del padre o del cliente 
        {
            if (errno == EINTR)
            {
                continue;
            }
            break;
        }

        int origen, destino;
        if (FD_ISSET(padre, &lectura))
        {
            origen = padre;
            destino = cliente;
        }
        else
        {
            origen = cliente;
            destino = padre;
        }
        ssize_t cantidad = recv(origen, datos, sizeof(datos), 0);
        if (cantidad < 0 && errno == EINTR)
        {
            continue;
        }
        if (cantidad <= 0)
        {
            break;
        }

        int resultado_envio = enviar_bytes(destino, datos, (size_t)cantidad);
        if (resultado_envio < 0)
        {
            break;
        }
    }
    close(cliente);
    close(padre);
}

int main(int argc, char **argv)
{
    int sock_tcp, opcion = 1, puerto = PUERTO_PREDETERMINADO, i, maximo, retorno;
    int sock_cliente, canal[2], id, resultado;
    char linea[TAM_LINEA];
    pid_t pid;
    socklen_t len;
    struct sockaddr_in my_addr, cliente_addr;
    struct timeval tv;
    fd_set readfds;

    if (argc > 2)
    {
        fprintf(stderr, "Uso: %s [puerto]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (argc >= 2)
    {
        puerto = puerto_valido(argv[1]);
        if (puerto == -1)
        {
            fprintf(stderr, "Puerto invalido.\n");
            return EXIT_FAILURE;
        }
    }
    // Inicializar el generador para mezclar las cartas.
    srand((unsigned int)time(NULL) ^ (unsigned int)getpid());
    inicializar_juego(); // pone el cero todos los valores, reinicia todo a 0
    for (i = 0; i < MAX_JUGADORES; i++)
    {
        canales[i].descriptor = -1; // no hay jugadores con -1 
    }
    // Preparar las funciones que atienden las seniales.
    if (signal(SIGCHLD, handler_sigchild) == SIG_ERR)
    {
        perror("signal SIGCHLD");
        return EXIT_FAILURE;
    }
    if (signal(SIGINT, detener) == SIG_ERR || signal(SIGTERM, detener) == SIG_ERR)  // Preparo el Ctr+C para salir
    {
        perror("signal");
        return EXIT_FAILURE;
    }
    // Crear y configurar la escucha TCP.
    sock_tcp = socket(AF_INET, SOCK_STREAM, 0);
    if (sock_tcp == -1)
    {
        perror("socket");
        return EXIT_FAILURE;
    }
    if (sock_tcp >= FD_SETSIZE)
    {
        fprintf(stderr, "El descriptor de escucha supera el limite de select.\n");
        close(sock_tcp);
        return EXIT_FAILURE;
    }
    if (setsockopt(sock_tcp, SOL_SOCKET, SO_REUSEADDR, &opcion, sizeof(opcion)) == -1) // Para volver abrir el puerto si abro y cierro
    {
        perror("setsockopt");
        close(sock_tcp);
        return EXIT_FAILURE;
    }
    if (fcntl(sock_tcp, F_SETFL, O_NONBLOCK) == -1)
    {
        perror("fcntl");
        close(sock_tcp);
        return EXIT_FAILURE;
    }
    // Configurar la direccion y el puerto del servidor.
    memset(&my_addr, 0, sizeof(my_addr));
    my_addr.sin_family = AF_INET;
    my_addr.sin_port = htons((unsigned short)puerto);
    my_addr.sin_addr.s_addr = INADDR_ANY;
    // Asignar la direccion y el puerto al socket.
    if (bind(sock_tcp, (struct sockaddr *)&my_addr, sizeof(my_addr)) == -1)
    {
        perror("bind");
        close(sock_tcp);
        return EXIT_FAILURE;
    }
    // Esperar conexiones nuevas.
    if (listen(sock_tcp, COLA_CONEXIONES) == -1)
    {
        perror("listen");
        close(sock_tcp);
        return EXIT_FAILURE;
    }
    FD_ZERO(&conjunto_master);
    FD_SET(sock_tcp, &conjunto_master);
    printf("Blackjack - Master PID %ld - TCP %d - hasta %d jugadores\n", (long)getpid(), puerto, MAX_JUGADORES);
    printf("Ctrl+C para finalizar.\n");
    fflush(stdout);

    // El padre atiende conexiones y mensajes de los hijos.
    while (!terminar)
    {
        readfds = conjunto_master;
        maximo = sock_tcp;
        for (i = 0; i < MAX_JUGADORES; i++)
        {
            if (canales[i].descriptor > maximo)
            {
                maximo = canales[i].descriptor;
            }
        }
        tv.tv_sec = TIMEOUT_SELECT;
        tv.tv_usec = 0;
        retorno = select(maximo + 1, &readfds, NULL, NULL, &tv); // Atiendo actividad de hijos o conexiones nuevas
        if (retorno == -1)
        {
            if (errno == EINTR)
            {
                continue;
            }
            perror("select master");
            break;
        }
        for (i = 0; i < MAX_JUGADORES; i++) // Atiendo a TODOS los canales
        {
            if (canales[i].descriptor < 0) // CANAL LIBRE 
            {
                continue;
            }
            if (canales[i].fallo) // CANAL CON FALLO -> CIERRO CONEXION 
            {
                cerrar_canal(i);
                continue;
            }
            if (!jugadores[i].conectado && time(NULL) - canales[i].ingreso >= TIMEOUT_REGISTRO)  // Conectado == 0 y Se paso de los 30 segundos 
            {
                enviar_mensaje(i, "ERROR Tiempo para registrarse agotado.\n");
                cerrar_canal(i);
                continue;
            }
            if (FD_ISSET(canales[i].descriptor, &readfds)) // Atiendo los canales 
            {
                resultado = recibir_linea(canales[i].descriptor, &canales[i].receptor, linea);
                if (resultado == 1)
                {
                    procesar_accion(i, linea);
                }
                else if (resultado <= 0)
                {
                    cerrar_canal(i);
                }
            }
        }
        
        // Veo si hay un nuevo jugador
        if (!FD_ISSET(sock_tcp, &readfds))
        {
            continue;
        }


        id = -1;
        len = sizeof(cliente_addr);
        sock_cliente = accept(sock_tcp, (struct sockaddr *)&cliente_addr, &len);  // acepto al cliente 
        if (sock_cliente == -1)
        {
            if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
            {
                perror("accept");
            }
            continue;
        }
        for (i = 0; i < MAX_JUGADORES; i++) 
        {
            if (canales[i].descriptor < 0)
            {
                id = i;
                break;
            }
        }
        if (id == -1)
        {
            enviar_todo(sock_cliente, "SERVIDOR_LLENO\n");
            close(sock_cliente);
            continue;
        }
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, canal) == -1)  // Creo comunicacion entre padre y el hijo
        {
            perror("socketpair");
            close(sock_cliente);
            continue;
        }
        if (sock_cliente >= FD_SETSIZE || canal[0] >= FD_SETSIZE || canal[1] >= FD_SETSIZE) // Comprovacion de tamaños de descriptores
        {
            close(sock_cliente);
            close(canal[0]);
            close(canal[1]);
            continue;
        }
        fflush(stdout);


        // Proceso hijo.
        pid = fork();
        if (pid == -1) 
        {
            perror("fork");
            close(sock_cliente);
            close(canal[0]);
            close(canal[1]);
            continue;
        }
        if (pid == 0)
        {
            // Cierro todas las copias heredadas de los canales del padre con lso hijos. Dejo solo la del CLIENTE y el extremo con el PADRE
            close(sock_tcp);
            close(canal[0]);
            for (i = 0; i < MAX_JUGADORES; i++)
            {
                if (canales[i].descriptor >= 0) 
                {
                    close(canales[i].descriptor);
                }
            }
            puente_cliente(sock_cliente, canal[1]); // Logica del Cliente
            _exit(EXIT_SUCCESS);
        }
        // El padre guarda su extremo del canal con el hijo.
        close(sock_cliente);
        close(canal[1]);
        printf("Master: conexion desde %s; hijo %ld; lugar %d.\n", inet_ntoa(cliente_addr.sin_addr), (long)pid, id);
        memset(&canales[id], 0, sizeof(canales[id]));
        canales[id].descriptor = canal[0];
        canales[id].ingreso = time(NULL);
        FD_SET(canal[0], &conjunto_master);
        enviar_mensaje(id, "CONECTADO Envia UNIRSE nombre.\n");
    }
    
    close(sock_tcp);
    for (i = 0; i < MAX_JUGADORES; i++)
    {
        if (canales[i].descriptor >= 0)
        {
            enviar_mensaje(i, "SERVIDOR_CERRADO\n");
            close(canales[i].descriptor);
        }
    }
    // Esperar a que terminen todos los hijos.
    while (waitpid(-1, NULL, 0) != -1 || errno == EINTR)
    {
    }
    printf("Master finalizado.\n");
    return EXIT_SUCCESS;
}
