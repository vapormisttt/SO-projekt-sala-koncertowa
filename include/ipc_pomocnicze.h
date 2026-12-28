#ifndef IPC_POMOCNICZE_H
#define IPC_POMOCNICZE_H

#include "komunikaty.h"

#include <stddef.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/types.h>

#if defined(__linux__)
union semun {
    int val;
    struct semid_ds *buf;
    unsigned short *array;
};
#endif

key_t wygeneruj_klucz_ipc(const char *sciezka, int id_projektu);

int utworz_pamiec_dzielona(key_t klucz, size_t rozmiar, int flagi);
void *dolacz_pamiec_dzielona(int shmid, int flagi);
int odlacz_pamiec_dzielona(const void *adres);
int usun_pamiec_dzielona(int shmid);

int utworz_semafor(key_t klucz, int liczba_semaforow, int flagi);
int ustaw_wartosc_semafora(int semid, int numer_semafora, int wartosc);
int operuj_semaforem(int semid, int numer_semafora, short operacja, short flagi);
int usun_semafor(int semid);

int utworz_kolejke(key_t klucz, int flagi);
int wyslij_komunikat(int msqid, const KomunikatIPC *komunikat, int flagi);
int odbierz_komunikat(int msqid, KomunikatIPC *komunikat, long typ, int flagi);
int usun_kolejke(int msqid);

#endif
