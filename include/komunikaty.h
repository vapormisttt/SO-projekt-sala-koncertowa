#ifndef KOMUNIKATY_H
#define KOMUNIKATY_H

#include "stale.h"

#include <stddef.h>
#include <sys/types.h>

#define MTYPE_REZERWACJA 1L
#define MTYPE_KASA 2L
#define MTYPE_POSREDNIK 3L
#define MTYPE_KONTROLA 4L
#define MTYPE_SZATNIA 5L
#define MTYPE_DYREKTOR 6L

#define ROZMIAR_OPISU_KOMUNIKATU 128

typedef enum {
    ZLECENIE_BRAK = 0,
    ZLECENIE_REZERWACJA = 1,
    ZLECENIE_OPLATA = 2,
    ZLECENIE_ANULUJ_REZERWACJE = 3,
    ZLECENIE_ZAKUP_KASA = 4,
    ZLECENIE_ZWROT_KASA = 5,
    ZLECENIE_ODSPRZEDAZ_POSREDNIK = 6,
    ZLECENIE_ZAKUP_POSREDNIK = 7,
    ZLECENIE_WEJSCIE_FOYER = 8,
    ZLECENIE_ODDAJ_ODZIEZ = 9,
    ZLECENIE_ODBIERZ_ODZIEZ = 10,
    ZLECENIE_WEJSCIE_SALA = 11,
    ZLECENIE_GONG = 12,
    ZLECENIE_ZAMKNIJ = 13,
    ZLECENIE_ODPOWIEDZ = 14
} TypZlecenia;

typedef struct {
    long typ;
    pid_t nadawca_pid;
    TypZlecenia typ_zlecenia;
    int id_miejsca;
    int id_lozy;
    int numer_zetonu;
    double cena;
    int status_odpowiedzi;
    char opis[ROZMIAR_OPISU_KOMUNIKATU];
} KomunikatIPC;

#define ROZMIAR_TRESCI_KOMUNIKATU (sizeof(KomunikatIPC) - sizeof(long))

_Static_assert(offsetof(KomunikatIPC, typ) == 0, "pole typ musi byc na poczatku KomunikatIPC");
_Static_assert(sizeof(KomunikatIPC) > sizeof(long), "rozmiar KomunikatIPC musi przekraczac sizeof(long)");

#endif
