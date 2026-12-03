// Reglas del Blackjack que ejecuta el padre.
#include "blackjack.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Carta mazo[52];
Jugador jugadores[MAX_JUGADORES];
Dealer dealer;
int proxima_carta, turno_actual, estado_ronda, numero_ronda;

void inicializar_juego(void)
{
    memset(jugadores, 0, sizeof(jugadores));
    memset(&dealer, 0, sizeof(dealer));
    proxima_carta = 0;
    numero_ronda = 0;
    turno_actual = -1;
    estado_ronda = SIN_RONDA;
}

void registrar_jugador(int id, const char *nombre)
{
    memset(&jugadores[id], 0, sizeof(jugadores[id]));
    jugadores[id].id = id;
    snprintf(jugadores[id].nombre, sizeof(jugadores[id].nombre), "%s", nombre);
    jugadores[id].conectado = 1;
    if (estado_ronda == RONDA_ACTIVA)
    {
        jugadores[id].estado = JUGADOR_ESPERANDO;
    }
    else
    {
        jugadores[id].estado = JUGADOR_LISTO;
    }
}

void crear_mazo(void)
{
    int palo, valor, indice = 0;
    for (palo = 0; palo < 4; palo++)
    {
        for (valor = 1; valor <= 13; valor++)
        {
            mazo[indice].valor = valor;
            mazo[indice].palo = palo;
            indice++;
        }
    }
    proxima_carta = 0;
}

void mezclar_mazo(void)
{
    int i, j;
    Carta auxiliar;
    // Mezclar las cartas del mazo.
    for (i = 51; i > 0; i--)
    {
        j = rand() % (i + 1);
        auxiliar = mazo[i];
        mazo[i] = mazo[j];
        mazo[j] = auxiliar;
    }
}

int calcular_puntaje(const Carta *mano, int cantidad)
{
    int total = 0, tiene_as = 0;
    for (int i = 0; i < cantidad; i++)
    {
        int valor = mano[i].valor;
        if (valor > 10)
        {
            total += 10;
        }
        else
        {
            total += valor;
        }
        if (valor == 1) tiene_as = 1;
    }
    // Contar un as como 11 si el total permite sumar diez.
    if (tiene_as && total <= 11) total += 10;
    return total;
}

int es_blackjack(const Carta *mano, int cantidad)
{
    if (cantidad == 2)
    {
        int puntos = calcular_puntaje(mano, cantidad);
        if (puntos == 21)
        {
            return 1; // Tiene dos cartas que suman 21.
        }
    }
    return 0; // La mano no tiene Blackjack.
}

static int repartir(Carta *mano, int *cantidad)
{
    if (proxima_carta >= 52 || *cantidad >= MAX_CARTAS) // Error: mazo agotado o maximo de cartas por mano alcanzado.
    {
        return -1;
    }
    // Agregar la carta y avanzar los contadores.
    mano[*cantidad] = mazo[proxima_carta];
    (*cantidad)++;
    proxima_carta++;
    return 0;
}

static void terminar_ronda(int anulada)
{
    turno_actual = -1;
    estado_ronda = RONDA_TERMINADA;
    for (int i = 0; i < MAX_JUGADORES; i++)
    {
        if (jugadores[i].estado == JUGADOR_ESPERANDO) jugadores[i].estado = JUGADOR_LISTO;
        if (anulada && jugadores[i].participa) jugadores[i].resultado = ANULADA;
    }
}

// Resolver la mano del dealer al terminar los turnos.
static void resolver_dealer(void)
{
    int i;
    int puntos;
    int puntos_dealer;
    int hay_jugador = 0;
    int natural_dealer;

    for (i = 0; i < MAX_JUGADORES; i++)
    {
        if (jugadores[i].participa && jugadores[i].estado != JUGADOR_PASADO)
        {
            hay_jugador = 1;
        }
    }

    // El dealer se planta con 17, incluso si un as vale 11.
    while (hay_jugador && calcular_puntaje(dealer.mano, dealer.cantidad_cartas) < 17)
    {
        if (repartir(dealer.mano, &dealer.cantidad_cartas) == -1)
        {
            terminar_ronda(1);
            return;
        }
    }

    puntos_dealer = calcular_puntaje(dealer.mano, dealer.cantidad_cartas);
    natural_dealer = es_blackjack(dealer.mano, dealer.cantidad_cartas);

    // Comparar cada mano con la del dealer.
    for (i = 0; i < MAX_JUGADORES; i++)
    {
        Jugador *jugador = &jugadores[i];
        if (!jugador->participa) continue;

        puntos = calcular_puntaje(jugador->mano, jugador->cantidad_cartas);
        int natural = es_blackjack(jugador->mano, jugador->cantidad_cartas);
        if (puntos > 21 || (natural_dealer && !natural))
            jugador->resultado = PIERDE;
        else if (puntos_dealer > 21 || puntos > puntos_dealer || (natural && !natural_dealer))
            jugador->resultado = GANA;
        else if (puntos == puntos_dealer)
            jugador->resultado = EMPATA;
        else
            jugador->resultado = PIERDE;
    }
    terminar_ronda(0);
}

void siguiente_turno(void)
{
    int i;
    // Buscar el siguiente jugador que pueda actuar.
    for (i = turno_actual + 1; i < MAX_JUGADORES; i++)
    {
        if (jugadores[i].participa && jugadores[i].estado == JUGADOR_JUGANDO)
        {
            turno_actual = i;
            return;
        }
    }
    resolver_dealer();
}

int iniciar_ronda(void)
{
    int i, vuelta, cantidad = 0;
    if (estado_ronda == RONDA_ACTIVA)
    {
        return -1;
    }
    for (i = 0; i < MAX_JUGADORES; i++)
    {
        cantidad += jugadores[i].conectado;
    }
    if (!cantidad)
    {
        return -1;
    }
    crear_mazo();
    mezclar_mazo();
    memset(&dealer, 0, sizeof(dealer));
    estado_ronda = RONDA_ACTIVA;
    numero_ronda++;
    turno_actual = -1;
    for (i = 0; i < MAX_JUGADORES; i++)
    {
        jugadores[i].participa = jugadores[i].conectado;
        jugadores[i].cantidad_cartas = 0;
        jugadores[i].resultado = SIN_RESULTADO;
        if (jugadores[i].conectado)
        {
            jugadores[i].estado = JUGADOR_JUGANDO;
        }
    }
    // Repartir una carta por jugador y al dealer en cada vuelta.
    for (vuelta = 0; vuelta < 2; vuelta++)
    {
        for (i = 0; i < MAX_JUGADORES; i++)
        {
            if (jugadores[i].participa)
            {
                (void)repartir(jugadores[i].mano, &jugadores[i].cantidad_cartas);
                // Comprobar si esta mano tiene Blackjack.
                if (es_blackjack(jugadores[i].mano, jugadores[i].cantidad_cartas))
                {
                    jugadores[i].estado = JUGADOR_PLANTADO;
                }
            }
        }
        (void)repartir(dealer.mano, &dealer.cantidad_cartas);
    }
    // Buscar el primer turno o resolver el dealer si todos terminaron.
    siguiente_turno();
    return 0;
}

static int es_su_turno(int id)
{
    if (id < 0 || id >= MAX_JUGADORES)
    {
        return 0;
    }
    if (estado_ronda != RONDA_ACTIVA || turno_actual != id)
    {
        return 0;
    }
    if (jugadores[id].estado != JUGADOR_JUGANDO)
    {
        return 0;
    }
    return 1; // Es el turno de este jugador.
}

int pedir_carta(int id)
{
    int puntos;

    if (es_su_turno(id) == 0)
    {
        return -1;
    }

    puntos = calcular_puntaje(jugadores[id].mano, jugadores[id].cantidad_cartas);
    if (puntos >= 21)
    {
        return -1;
    }

    if (repartir(jugadores[id].mano, &jugadores[id].cantidad_cartas) == -1)
    {
        terminar_ronda(1);
        return 0;
    }

    puntos = calcular_puntaje(jugadores[id].mano, jugadores[id].cantidad_cartas);
    if (puntos > 21)
    {
        jugadores[id].estado = JUGADOR_PASADO;
    }
    else if (puntos == 21)
    {
        jugadores[id].estado = JUGADOR_PLANTADO;
    }

    if (jugadores[id].estado != JUGADOR_JUGANDO)
    {
        siguiente_turno();
    }
    return 0;
}

int plantarse(int id)
{
    if (es_su_turno(id) == 0)
    {
        return -1;
    }
    jugadores[id].estado = JUGADOR_PLANTADO;
    siguiente_turno();
    return 0;
}

void desconectar_jugador(int id)
{
    jugadores[id].conectado = 0;
    jugadores[id].participa = 0;
    jugadores[id].estado = JUGADOR_DESCONECTADO;
    if (estado_ronda == RONDA_ACTIVA && turno_actual == id)
    {
        siguiente_turno();
    }
}

void texto_cartas(const Carta *mano, int cantidad, char *texto, size_t capacidad)
{
    const char *valores[] = {"?", "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K"};
    const char *palos[] = {"C", "D", "T", "P"};
    size_t usados = 0;
    int i, escritos;
    const char *separador;
    if (!capacidad)
    {
        return;
    }
    texto[0] = '\0';
    if (!cantidad)
    {
        snprintf(texto, capacidad, "-");
        return;
    }
    for (i = 0; i < cantidad; i++)
    {
        if (i == 0)
        {
            separador = "";
        }
        else
        {
            separador = " ";
        }
        escritos = snprintf(texto + usados, capacidad - usados, "%s%s-%s", separador,
                            valores[mano[i].valor], palos[mano[i].palo]);
        if (escritos < 0 || (size_t)escritos >= capacidad - usados)
        {
            return;
        }
        usados += (size_t)escritos;
    }
}

const char *nombre_estado(int estado)
{
    const char *nombres[] = {"VACIO",    "ESPERANDO", "LISTO",       "JUGANDO",
                             "PLANTADO", "PASADO",    "DESCONECTADO"};
    if (estado >= 0 && estado <= JUGADOR_DESCONECTADO)
    {
        return nombres[estado];
    }
    return "DESCONOCIDO";
}

const char *nombre_resultado(int resultado)
{
    const char *nombres[] = {"-", "GANA", "PIERDE", "EMPATA", "ANULADA"};
    if (resultado >= 0 && resultado <= ANULADA)
    {
        return nombres[resultado];
    }
    return "-";
}
