#include "bledy.h"
#include "ipc_pomocnicze.h"
#include "konfiguracja.h"
#include "sala.h"
#include "stale.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define SCIEZKA_KLUCZA_TESTU "logi/test_ipc_ftok.key"

static int utworz_plik_klucza(const char *sciezka)
{
    int fd = open(sciezka, O_CREAT | O_WRONLY, UPRAWNIENIA_IPC);

    if (fd == -1) {
        zglos_blad_systemowy(sciezka);
        return BLAD_IO;
    }

    if (close(fd) == -1) {
        zglos_blad_systemowy("close(plik_klucza_testu)");
        return BLAD_IO;
    }

    return BLAD_BRAK;
}

int main(void)
{
    KonfiguracjaSymulacji konf;
    key_t klucz_shm = (key_t)-1;
    key_t klucz_sem = (key_t)-1;
    key_t klucz_msg = (key_t)-1;
    int shmid = -1;
    int semid = -1;
    int msqid = -1;
    int pipe_fd[2] = {-1, -1};
    PamiecDzielona *pam = NULL;
    struct shmid_ds shm_info;
    struct semid_ds sem_info;
    struct msqid_ds msg_info;
    union semun sem_arg;
    KomunikatIPC wyslany;
    KomunikatIPC odebrany;
    int plik_utworzony = 0;
    int blokady_gotowe = 0;
    int wynik = KOD_WYJSCIA_BLAD_IPC;

    memset(&wyslany, 0, sizeof(wyslany));
    memset(&odebrany, 0, sizeof(odebrany));

    if (utworz_plik_klucza(SCIEZKA_KLUCZA_TESTU) != BLAD_BRAK) {
        goto sprzatanie;
    }
    plik_utworzony = 1;

    klucz_shm = wygeneruj_klucz_ipc(SCIEZKA_KLUCZA_TESTU, 'T');
    klucz_sem = wygeneruj_klucz_ipc(SCIEZKA_KLUCZA_TESTU, 'U');
    klucz_msg = wygeneruj_klucz_ipc(SCIEZKA_KLUCZA_TESTU, 'V');
    if (klucz_shm == (key_t)-1 || klucz_sem == (key_t)-1 || klucz_msg == (key_t)-1) {
        goto sprzatanie;
    }

    shmid = utworz_pamiec_dzielona(klucz_shm, sizeof(PamiecDzielona), IPC_CREAT | IPC_EXCL);
    if (shmid < 0) {
        goto sprzatanie;
    }
    if (shmctl(shmid, IPC_STAT, &shm_info) == -1) {
        zglos_blad_systemowy("shmctl(IPC_STAT)");
        goto sprzatanie;
    }
    if ((shm_info.shm_perm.mode & 0777) != UPRAWNIENIA_IPC) {
        zglos_wyjatek(BLAD_IPC, "nieprawidlowe uprawnienia pamieci dzielonej");
        goto sprzatanie;
    }

    pam = (PamiecDzielona *)dolacz_pamiec_dzielona(shmid, 0);
    if (pam == NULL) {
        goto sprzatanie;
    }
    memset(pam, 0, sizeof(*pam));

    ustaw_konfiguracje_domyslna(&konf);
    if (inicjalizuj_sale(pam, &konf) != BLAD_BRAK) {
        goto sprzatanie;
    }
    blokady_gotowe = 1;

    if (sprobuj_zablokowac_fotel(pam, 0) != BLAD_BRAK || odblokuj_fotel(pam, 0) != BLAD_BRAK) {
        goto sprzatanie;
    }
    if (sprobuj_zablokowac_loze(pam, 0) != BLAD_BRAK || odblokuj_loze(pam, 0) != BLAD_BRAK) {
        goto sprzatanie;
    }
    printf("TEST_IPC pamiec_dzielona=OK id=%d miejsca=%d loze=%d uprawnienia=0600\n",
        shmid, pam->liczba_miejsc, pam->liczba_loz);

    semid = utworz_semafor(klucz_sem, 1, IPC_CREAT | IPC_EXCL);
    if (semid < 0) {
        goto sprzatanie;
    }
    sem_arg.buf = &sem_info;
    if (semctl(semid, 0, IPC_STAT, sem_arg) == -1) {
        zglos_blad_systemowy("semctl(IPC_STAT)");
        goto sprzatanie;
    }
    if ((sem_info.sem_perm.mode & 0777) != UPRAWNIENIA_IPC) {
        zglos_wyjatek(BLAD_IPC, "nieprawidlowe uprawnienia semafora");
        goto sprzatanie;
    }
    if (ustaw_wartosc_semafora(semid, 0, 1) != BLAD_BRAK) {
        goto sprzatanie;
    }
    if (operuj_semaforem(semid, 0, -1, 0) != BLAD_BRAK || operuj_semaforem(semid, 0, 1, 0) != BLAD_BRAK) {
        goto sprzatanie;
    }
    printf("TEST_IPC semafor=OK id=%d uprawnienia=0600\n", semid);

    msqid = utworz_kolejke(klucz_msg, IPC_CREAT | IPC_EXCL);
    if (msqid < 0) {
        goto sprzatanie;
    }
    if (msgctl(msqid, IPC_STAT, &msg_info) == -1) {
        zglos_blad_systemowy("msgctl(IPC_STAT)");
        goto sprzatanie;
    }
    if ((msg_info.msg_perm.mode & 0777) != UPRAWNIENIA_IPC) {
        zglos_wyjatek(BLAD_IPC, "nieprawidlowe uprawnienia kolejki");
        goto sprzatanie;
    }

    wyslany.typ = MTYPE_KASA;
    wyslany.nadawca_pid = getpid();
    wyslany.typ_zlecenia = ZLECENIE_ZAKUP_KASA;
    wyslany.id_miejsca = 0;
    wyslany.cena = konf.cena_parter;
    snprintf(wyslany.opis, sizeof(wyslany.opis), "test_ipc");
    if (wyslij_komunikat(msqid, &wyslany, 0) != BLAD_BRAK) {
        goto sprzatanie;
    }
    if (odbierz_komunikat(msqid, &odebrany, MTYPE_KASA, 0) != BLAD_BRAK) {
        goto sprzatanie;
    }
    if (odebrany.typ_zlecenia != ZLECENIE_ZAKUP_KASA || strcmp(odebrany.opis, "test_ipc") != 0) {
        zglos_wyjatek(BLAD_IPC, "odebrany komunikat nie zgadza sie z wyslanym");
        goto sprzatanie;
    }
    printf("TEST_IPC kolejka=OK id=%d rozmiar_tresci=%zu uprawnienia=0600\n",
        msqid, ROZMIAR_TRESCI_KOMUNIKATU);

    if (utworz_kanal_gotowosci(pipe_fd) != BLAD_BRAK) {
        goto sprzatanie;
    }
    if (zglos_gotowosc_procesu(pipe_fd[1], getpid()) != BLAD_BRAK) {
        goto sprzatanie;
    }
    if (oczekuj_na_gotowosc_dzieci(pipe_fd[0], 1) != BLAD_BRAK) {
        goto sprzatanie;
    }
    printf("TEST_IPC pipe=OK\n");

    wynik = KOD_WYJSCIA_SUKCES;

sprzatanie:
    if (pipe_fd[0] >= 0) {
        if (zamknij_deskryptor_kanalu(pipe_fd[0]) != BLAD_BRAK) {
            wynik = KOD_WYJSCIA_BLAD_IPC;
        }
        pipe_fd[0] = -1;
    }
    if (pipe_fd[1] >= 0) {
        if (zamknij_deskryptor_kanalu(pipe_fd[1]) != BLAD_BRAK) {
            wynik = KOD_WYJSCIA_BLAD_IPC;
        }
        pipe_fd[1] = -1;
    }
    if (blokady_gotowe && pam != NULL) {
        if (zniszcz_blokady_miejsc(pam) != BLAD_BRAK) {
            wynik = KOD_WYJSCIA_BLAD_IPC;
        }
    }
    if (pam != NULL) {
        if (odlacz_pamiec_dzielona(pam) != BLAD_BRAK) {
            wynik = KOD_WYJSCIA_BLAD_IPC;
        }
        pam = NULL;
    }
    if (msqid >= 0) {
        if (usun_kolejke(msqid) != BLAD_BRAK) {
            wynik = KOD_WYJSCIA_BLAD_IPC;
        }
        msqid = -1;
    }
    if (semid >= 0) {
        if (usun_semafor(semid) != BLAD_BRAK) {
            wynik = KOD_WYJSCIA_BLAD_IPC;
        }
        semid = -1;
    }
    if (shmid >= 0) {
        if (usun_pamiec_dzielona(shmid) != BLAD_BRAK) {
            wynik = KOD_WYJSCIA_BLAD_IPC;
        }
        shmid = -1;
    }
    if (plik_utworzony) {
        if (unlink(SCIEZKA_KLUCZA_TESTU) == -1 && errno != ENOENT) {
            zglos_blad_systemowy(SCIEZKA_KLUCZA_TESTU);
            wynik = KOD_WYJSCIA_BLAD_IPC;
        }
    }

    if (wynik == KOD_WYJSCIA_SUKCES) {
        printf("TEST_IPC SUKCES: wszystkie zasoby IPC utworzone i usuniete\n");
    } else {
        printf("TEST_IPC BLAD\n");
    }

    return wynik;
}
