#ifndef PROTOCOL_H
#define PROTOCOL_H
#include <stddef.h>

#define PUERTO_PREDETERMINADO 3490
#define TAM_LINEA 512

// Guardar la parte recibida de una linea.
typedef struct
{
    char datos[TAM_LINEA];
    size_t usados;
} Receptor;
// Devuelve 1 con una linea completa.
// Devuelve 2 si faltan datos.
// Devuelve 0 si se cerro la conexion.
// Devuelve -1 si hubo un error.
int recibir_linea(int descriptor, Receptor *receptor, char *linea);
int enviar_bytes(int descriptor, const char *texto, size_t total);
int enviar_todo(int descriptor, const char *texto);
int puerto_valido(const char *texto);
int nombre_valido(const char *nombre);
#endif
