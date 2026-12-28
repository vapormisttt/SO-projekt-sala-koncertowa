#include "ipc_pomocnicze.h"
#include "bledy.h"
#include "stale.h"

#include <errno.h>
#include <limits.h>

static int zbuduj_flagi_ipc(int flagi)
{
    return (flagi & (IPC_CREAT | IPC_EXCL)) | UPRAWNIENIA_IPC;
}

key_t wygeneruj_klucz_ipc(const char *sciezka, int id_projektu)
{
    key_t klucz;

    if (sciezka == NULL || sciezka[0] == '\0' || id_projektu == 0) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna sciezka lub id_projektu dla ftok");
        return (key_t)-1;
    }

    klucz = ftok(sciezka, id_projektu);
    if (klucz == (key_t)-1) {
        zglos_blad_systemowy(sciezka);
        return (key_t)-1;
    }

    return klucz;
}

int utworz_pamiec_dzielona(key_t klucz, size_t rozmiar, int flagi)
{
    int shmid;

    if ((flagi & IPC_CREAT) != 0 && rozmiar == 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "rozmiar pamieci dzielonej musi byc wiekszy od 0");
    }

    shmid = shmget(klucz, rozmiar, zbuduj_flagi_ipc(flagi));
    if (shmid == -1) {
        zglos_blad_systemowy("shmget");
        return -1;
    }

    return shmid;
}

void *dolacz_pamiec_dzielona(int shmid, int flagi)
{
    void *adres;

    if (shmid < 0) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny identyfikator shmid");
        return NULL;
    }

    adres = shmat(shmid, NULL, flagi);
    if (adres == (void *)-1) {
        zglos_blad_systemowy("shmat");
        return NULL;
    }

    return adres;
}

int odlacz_pamiec_dzielona(const void *adres)
{
    if (adres == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik pamieci dzielonej jest NULL");
    }

    if (shmdt(adres) == -1) {
        zglos_blad_systemowy("shmdt");
        return BLAD_IPC;
    }

    return BLAD_BRAK;
}

int usun_pamiec_dzielona(int shmid)
{
    if (shmid < 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny identyfikator shmid");
    }

    if (shmctl(shmid, IPC_RMID, NULL) == -1) {
        zglos_blad_systemowy("shmctl(IPC_RMID)");
        return BLAD_IPC;
    }

    return BLAD_BRAK;
}

int utworz_semafor(key_t klucz, int liczba_semaforow, int flagi)
{
    int semid;

    if ((flagi & IPC_CREAT) != 0 && liczba_semaforow <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "liczba semaforow musi byc wieksza od 0");
    }

    if (liczba_semaforow < 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "liczba semaforow nie moze byc ujemna");
    }

    semid = semget(klucz, liczba_semaforow, zbuduj_flagi_ipc(flagi));
    if (semid == -1) {
        zglos_blad_systemowy("semget");
        return -1;
    }

    return semid;
}

int ustaw_wartosc_semafora(int semid, int numer_semafora, int wartosc)
{
    union semun argument;

    if (semid < 0 || numer_semafora < 0 || wartosc < 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny semid, numer semafora lub wartosc");
    }

    argument.val = wartosc;
    if (semctl(semid, numer_semafora, SETVAL, argument) == -1) {
        zglos_blad_systemowy("semctl(SETVAL)");
        return BLAD_IPC;
    }

    return BLAD_BRAK;
}

int operuj_semaforem(int semid, int numer_semafora, short operacja, short flagi)
{
    struct sembuf op;

    if (semid < 0 || numer_semafora < 0 || numer_semafora > USHRT_MAX) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny semid lub numer semafora");
    }

    op.sem_num = (unsigned short)numer_semafora;
    op.sem_op = operacja;
    op.sem_flg = flagi;

    while (semop(semid, &op, 1) == -1) {
        int kod_errno = errno;

        if (kod_errno == EINTR) {
            continue;
        }
        if ((flagi & IPC_NOWAIT) != 0 && kod_errno == EAGAIN) {
            errno = kod_errno;
            return BLAD_LIMIT_PRZEKROCZONY;
        }
        errno = kod_errno;
        zglos_blad_systemowy("semop");
        return BLAD_IPC;
    }

    return BLAD_BRAK;
}

int usun_semafor(int semid)
{
    if (semid < 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny identyfikator semid");
    }

    if (semctl(semid, 0, IPC_RMID) == -1) {
        zglos_blad_systemowy("semctl(IPC_RMID)");
        return BLAD_IPC;
    }

    return BLAD_BRAK;
}

int utworz_kolejke(key_t klucz, int flagi)
{
    int msqid = msgget(klucz, zbuduj_flagi_ipc(flagi));

    if (msqid == -1) {
        zglos_blad_systemowy("msgget");
        return -1;
    }

    return msqid;
}

int wyslij_komunikat(int msqid, const KomunikatIPC *komunikat, int flagi)
{
    if (msqid < 0 || komunikat == NULL || komunikat->typ <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne argumenty wyslij_komunikat");
    }

    if (msgsnd(msqid, komunikat, ROZMIAR_TRESCI_KOMUNIKATU, flagi) == -1) {
        int kod_errno = errno;

        if (kod_errno == EINTR) {
            errno = kod_errno;
            return BLAD_SYSTEMOWY;
        }
        if ((flagi & IPC_NOWAIT) != 0 && kod_errno == EAGAIN) {
            errno = kod_errno;
            return BLAD_LIMIT_PRZEKROCZONY;
        }
        errno = kod_errno;
        zglos_blad_systemowy("msgsnd");
        return BLAD_IPC;
    }

    return BLAD_BRAK;
}

int odbierz_komunikat(int msqid, KomunikatIPC *komunikat, long typ, int flagi)
{
    ssize_t odebrane;

    if (msqid < 0 || komunikat == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne argumenty odbierz_komunikat");
    }

    odebrane = msgrcv(msqid, komunikat, ROZMIAR_TRESCI_KOMUNIKATU, typ, flagi);
    if (odebrane == -1) {
        int kod_errno = errno;

        if (kod_errno == EINTR) {
            errno = kod_errno;
            return BLAD_SYSTEMOWY;
        }
        if ((flagi & IPC_NOWAIT) != 0 && kod_errno == ENOMSG) {
            errno = kod_errno;
            return BLAD_IPC;
        }
        errno = kod_errno;
        zglos_blad_systemowy("msgrcv");
        return BLAD_IPC;
    }

    return BLAD_BRAK;
}

int usun_kolejke(int msqid)
{
    if (msqid < 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny identyfikator msqid");
    }

    if (msgctl(msqid, IPC_RMID, NULL) == -1) {
        zglos_blad_systemowy("msgctl(IPC_RMID)");
        return BLAD_IPC;
    }

    return BLAD_BRAK;
}
