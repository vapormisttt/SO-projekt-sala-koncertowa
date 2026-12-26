#include "konfiguracja.h"
#include "bledy.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>

#define LICZBA_PROCESOW_STALYCH 6
#define TOLERANCJA_SUMY_PROCENTOW 0.01

static void usun_koniec_linii(char *linia)
{
    size_t dlugosc = strlen(linia);

    while (dlugosc > 0 && (linia[dlugosc - 1] == '\n' || linia[dlugosc - 1] == '\r')) {
        linia[--dlugosc] = '\0';
    }
}

static char *przytnij_spacje(char *tekst)
{
    char *koniec;

    while (*tekst != '\0' && isspace((unsigned char)*tekst)) {
        tekst++;
    }

    koniec = tekst + strlen(tekst);
    while (koniec > tekst && isspace((unsigned char)koniec[-1])) {
        koniec--;
    }
    *koniec = '\0';

    return tekst;
}

static int parsuj_int(const char *tekst, int *wynik)
{
    char *koniec = NULL;
    long wartosc;

    if (tekst == NULL || wynik == NULL || tekst[0] == '\0') {
        return BLAD_NIEPRAWIDLOWY_ARGUMENT;
    }

    errno = 0;
    wartosc = strtol(tekst, &koniec, 10);
    if (koniec == tekst || errno != 0 || wartosc < INT_MIN || wartosc > INT_MAX) {
        return BLAD_NIEPRAWIDLOWY_ARGUMENT;
    }

    while (*koniec != '\0' && isspace((unsigned char)*koniec)) {
        koniec++;
    }
    if (*koniec != '\0') {
        return BLAD_NIEPRAWIDLOWY_ARGUMENT;
    }

    *wynik = (int)wartosc;
    return BLAD_BRAK;
}

static int parsuj_double(const char *tekst, double *wynik)
{
    char *koniec = NULL;
    double wartosc;

    if (tekst == NULL || wynik == NULL || tekst[0] == '\0') {
        return BLAD_NIEPRAWIDLOWY_ARGUMENT;
    }

    errno = 0;
    wartosc = strtod(tekst, &koniec);
    if (koniec == tekst || errno != 0 || !isfinite(wartosc)) {
        return BLAD_NIEPRAWIDLOWY_ARGUMENT;
    }

    while (*koniec != '\0' && isspace((unsigned char)*koniec)) {
        koniec++;
    }
    if (*koniec != '\0') {
        return BLAD_NIEPRAWIDLOWY_ARGUMENT;
    }

    *wynik = wartosc;
    return BLAD_BRAK;
}

static int ustaw_parametr(KonfiguracjaSymulacji *konf, const char *klucz, const char *wartosc, int numer_linii)
{
    char komunikat[ROZMIAR_BUFORA_KOMUNIKATU];
    int wartosc_int = 0;
    double wartosc_double = 0.0;
    int blad = BLAD_BRAK;

    if (strcmp(klucz, "liczba_miejsc_parteru") == 0) {
        blad = parsuj_int(wartosc, &wartosc_int);
        if (blad == BLAD_BRAK) {
            konf->liczba_miejsc_parteru = wartosc_int;
        }
    } else if (strcmp(klucz, "liczba_miejsc_balkonu") == 0) {
        blad = parsuj_int(wartosc, &wartosc_int);
        if (blad == BLAD_BRAK) {
            konf->liczba_miejsc_balkonu = wartosc_int;
        }
    } else if (strcmp(klucz, "liczba_loz") == 0) {
        blad = parsuj_int(wartosc, &wartosc_int);
        if (blad == BLAD_BRAK) {
            konf->liczba_loz = wartosc_int;
        }
    } else if (strcmp(klucz, "liczba_miejsc_w_lozy") == 0) {
        blad = parsuj_int(wartosc, &wartosc_int);
        if (blad == BLAD_BRAK) {
            konf->liczba_miejsc_w_lozy = wartosc_int;
        }
    } else if (strcmp(klucz, "liczba_klientow") == 0) {
        blad = parsuj_int(wartosc, &wartosc_int);
        if (blad == BLAD_BRAK) {
            konf->liczba_klientow = wartosc_int;
        }
    } else if (strcmp(klucz, "timeout_rezerwacji_s") == 0) {
        blad = parsuj_int(wartosc, &wartosc_int);
        if (blad == BLAD_BRAK) {
            konf->timeout_rezerwacji_s = wartosc_int;
        }
    } else if (strcmp(klucz, "prog_duzej_puli_posrednika") == 0) {
        blad = parsuj_int(wartosc, &wartosc_int);
        if (blad == BLAD_BRAK) {
            konf->prog_duzej_puli_posrednika = wartosc_int;
        }
    } else if (strcmp(klucz, "skala_czasu_ms") == 0) {
        blad = parsuj_int(wartosc, &wartosc_int);
        if (blad == BLAD_BRAK) {
            konf->skala_czasu_ms = wartosc_int;
        }
    } else if (strcmp(klucz, "cena_parter") == 0) {
        blad = parsuj_double(wartosc, &wartosc_double);
        if (blad == BLAD_BRAK) {
            konf->cena_parter = wartosc_double;
        }
    } else if (strcmp(klucz, "cena_balkon") == 0) {
        blad = parsuj_double(wartosc, &wartosc_double);
        if (blad == BLAD_BRAK) {
            konf->cena_balkon = wartosc_double;
        }
    } else if (strcmp(klucz, "cena_loza") == 0) {
        blad = parsuj_double(wartosc, &wartosc_double);
        if (blad == BLAD_BRAK) {
            konf->cena_loza = wartosc_double;
        }
    } else if (strcmp(klucz, "procent_zwrotow_kasa") == 0) {
        blad = parsuj_double(wartosc, &wartosc_double);
        if (blad == BLAD_BRAK) {
            konf->procent_zwrotow_kasa = wartosc_double;
        }
    } else if (strcmp(klucz, "procent_odsprzedazy_posrednik") == 0) {
        blad = parsuj_double(wartosc, &wartosc_double);
        if (blad == BLAD_BRAK) {
            konf->procent_odsprzedazy_posrednik = wartosc_double;
        }
    } else if (strcmp(klucz, "procent_szukajacych_posrednika") == 0) {
        blad = parsuj_double(wartosc, &wartosc_double);
        if (blad == BLAD_BRAK) {
            konf->procent_szukajacych_posrednika = wartosc_double;
        }
    } else if (strcmp(klucz, "procent_gong_1") == 0) {
        blad = parsuj_double(wartosc, &wartosc_double);
        if (blad == BLAD_BRAK) {
            konf->procent_gong_1 = wartosc_double;
        }
    } else if (strcmp(klucz, "procent_gong_2") == 0) {
        blad = parsuj_double(wartosc, &wartosc_double);
        if (blad == BLAD_BRAK) {
            konf->procent_gong_2 = wartosc_double;
        }
    } else if (strcmp(klucz, "procent_gong_3") == 0) {
        blad = parsuj_double(wartosc, &wartosc_double);
        if (blad == BLAD_BRAK) {
            konf->procent_gong_3 = wartosc_double;
        }
    } else if (strcmp(klucz, "sciezka_logu") == 0) {
        if (wartosc == NULL || wartosc[0] == '\0' || strlen(wartosc) >= sizeof(konf->sciezka_logu)) {
            if (numer_linii > 0) {
                snprintf(komunikat, sizeof(komunikat), "niepoprawna sciezka_logu w linii %d", numer_linii);
            } else {
                snprintf(komunikat, sizeof(komunikat), "niepoprawna lub zbyt dluga sciezka_logu");
            }
            return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
        }
        snprintf(konf->sciezka_logu, sizeof(konf->sciezka_logu), "%s", wartosc);
    } else {
        if (numer_linii > 0) {
            snprintf(komunikat, sizeof(komunikat), "nieznany klucz konfiguracji '%s' w linii %d", klucz, numer_linii);
        } else {
            snprintf(komunikat, sizeof(komunikat), "nieznany parametr konfiguracji '%s'", klucz);
        }
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
    }

    if (blad != BLAD_BRAK) {
        if (numer_linii > 0) {
            snprintf(komunikat, sizeof(komunikat), "niepoprawna liczba '%s' dla klucza '%s' w linii %d", wartosc, klucz, numer_linii);
        } else {
            snprintf(komunikat, sizeof(komunikat), "niepoprawna liczba '%s' dla parametru '%s'", wartosc, klucz);
        }
        return zglos_wyjatek(blad, komunikat);
    }

    return BLAD_BRAK;
}

static int sprawdz_procent(double wartosc, const char *nazwa)
{
    char komunikat[ROZMIAR_BUFORA_KOMUNIKATU];

    if (!isfinite(wartosc) || wartosc < 0.0 || wartosc > 100.0) {
        snprintf(komunikat, sizeof(komunikat), "parametr %s musi miescic sie w przedziale [0, 100]", nazwa);
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
    }

    return BLAD_BRAK;
}

static const char *mapuj_krotka_flage(const char *arg)
{
    if (strcmp(arg, "-P") == 0) {
        return "liczba_miejsc_parteru";
    }
    if (strcmp(arg, "-B") == 0) {
        return "liczba_miejsc_balkonu";
    }
    if (strcmp(arg, "-L") == 0) {
        return "liczba_loz";
    }
    if (strcmp(arg, "-m") == 0) {
        return "liczba_miejsc_w_lozy";
    }
    if (strcmp(arg, "-K") == 0) {
        return "liczba_klientow";
    }
    if (strcmp(arg, "-t") == 0) {
        return "timeout_rezerwacji_s";
    }
    if (strcmp(arg, "-p") == 0) {
        return "prog_duzej_puli_posrednika";
    }
    if (strcmp(arg, "-s") == 0) {
        return "skala_czasu_ms";
    }
    if (strcmp(arg, "-l") == 0) {
        return "sciezka_logu";
    }
    return NULL;
}

void ustaw_konfiguracje_domyslna(KonfiguracjaSymulacji *konf)
{
    sprawdz_wskaznik(konf, "ustaw_konfiguracje_domyslna");

    konf->liczba_miejsc_parteru = 60;
    konf->liczba_miejsc_balkonu = 24;
    konf->liczba_loz = LICZBA_LOZ;
    konf->liczba_miejsc_w_lozy = MIEJSC_W_LOZY;
    konf->liczba_klientow = 40;
    konf->timeout_rezerwacji_s = 5;
    konf->prog_duzej_puli_posrednika = 5;
    konf->skala_czasu_ms = 100;
    konf->cena_parter = 120.0;
    konf->cena_balkon = 90.0;
    konf->cena_loza = 200.0;
    konf->procent_zwrotow_kasa = 10.0;
    konf->procent_odsprzedazy_posrednik = 10.0;
    konf->procent_szukajacych_posrednika = 50.0;
    konf->procent_gong_1 = 90.0;
    konf->procent_gong_2 = 9.99;
    konf->procent_gong_3 = 0.01;
    snprintf(konf->sciezka_logu, sizeof(konf->sciezka_logu), "%s", DOMYSLNA_SCIEZKA_LOGU);
}

int wczytaj_konfiguracje_z_pliku(const char *sciezka, KonfiguracjaSymulacji *konf)
{
    FILE *plik;
    char linia[ROZMIAR_BUFORA_LINII];
    char komunikat[ROZMIAR_BUFORA_KOMUNIKATU];
    int numer_linii = 0;

    if (sciezka == NULL || sciezka[0] == '\0' || konf == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna sciezka pliku lub wskaznik konfiguracji");
    }

    plik = fopen(sciezka, "r");
    if (plik == NULL) {
        zglos_blad_systemowy(sciezka);
        return BLAD_IO;
    }

    while (fgets(linia, sizeof(linia), plik) != NULL) {
        char *separator;
        char *klucz;
        char *wartosc;
        size_t dlugosc = strlen(linia);

        numer_linii++;

        if (dlugosc > 0 && linia[dlugosc - 1] != '\n' && !feof(plik)) {
            snprintf(komunikat, sizeof(komunikat), "zbyt dluga linia %d w pliku konfiguracji %s", numer_linii, sciezka);
            if (fclose(plik) != 0) {
                zglos_ostrzezenie_systemowe(sciezka);
            }
            return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
        }

        usun_koniec_linii(linia);
        klucz = przytnij_spacje(linia);
        if (klucz[0] == '\0' || klucz[0] == '#' || klucz[0] == ';') {
            continue;
        }

        separator = strchr(klucz, '=');
        if (separator == NULL) {
            snprintf(komunikat, sizeof(komunikat), "brak znaku '=' w linii %d pliku %s", numer_linii, sciezka);
            if (fclose(plik) != 0) {
                zglos_ostrzezenie_systemowe(sciezka);
            }
            return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
        }

        *separator = '\0';
        klucz = przytnij_spacje(klucz);
        wartosc = przytnij_spacje(separator + 1);

        if (klucz[0] == '\0') {
            snprintf(komunikat, sizeof(komunikat), "pusty klucz w linii %d pliku %s", numer_linii, sciezka);
            if (fclose(plik) != 0) {
                zglos_ostrzezenie_systemowe(sciezka);
            }
            return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
        }

        if (ustaw_parametr(konf, klucz, wartosc, numer_linii) != BLAD_BRAK) {
            if (fclose(plik) != 0) {
                zglos_ostrzezenie_systemowe(sciezka);
            }
            return BLAD_NIEPRAWIDLOWY_ARGUMENT;
        }
    }

    if (ferror(plik)) {
        zglos_blad_systemowy(sciezka);
        if (fclose(plik) != 0) {
            zglos_ostrzezenie_systemowe(sciezka);
        }
        return BLAD_IO;
    }

    if (fclose(plik) != 0) {
        zglos_blad_systemowy(sciezka);
        return BLAD_IO;
    }

    return BLAD_BRAK;
}

int wczytaj_argumenty_cli(int argc, char *argv[], KonfiguracjaSymulacji *konf)
{
    char komunikat[ROZMIAR_BUFORA_KOMUNIKATU];
    const char *sciezka_konf = NULL;
    int i;

    if (konf == NULL || (argc > 0 && argv == NULL)) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne argumenty wywolania wczytaj_argumenty_cli");
    }

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--konfig") == 0) {
            if (i + 1 >= argc) {
                return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "brak sciezki po fladze -c/--konfig");
            }
            sciezka_konf = argv[++i];
        } else if (strncmp(argv[i], "--konfig=", 9) == 0) {
            sciezka_konf = argv[i] + 9;
            if (sciezka_konf[0] == '\0') {
                return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "pusta sciezka w argumencie --konfig=");
            }
        }
    }

    if (sciezka_konf != NULL) {
        int blad = wczytaj_konfiguracje_z_pliku(sciezka_konf, konf);
        if (blad != BLAD_BRAK) {
            return blad;
        }
    }

    for (i = 1; i < argc; i++) {
        const char *arg = argv[i];
        const char *klucz = NULL;
        const char *wartosc = NULL;
        char kopia_klucza[ROZMIAR_BUFORA_LINII];

        if (strcmp(arg, "-c") == 0 || strcmp(arg, "--konfig") == 0) {
            i++;
            continue;
        }
        if (strncmp(arg, "--konfig=", 9) == 0) {
            continue;
        }

        klucz = mapuj_krotka_flage(arg);
        if (klucz != NULL) {
            if (i + 1 >= argc) {
                snprintf(komunikat, sizeof(komunikat), "brak wartosci po fladze '%s'", arg);
                return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
            }
            wartosc = argv[++i];
        } else if (strncmp(arg, "--", 2) == 0) {
            const char *rownosc = strchr(arg + 2, '=');
            if (rownosc != NULL) {
                size_t dl = (size_t)(rownosc - (arg + 2));
                if (dl == 0 || dl >= sizeof(kopia_klucza)) {
                    snprintf(komunikat, sizeof(komunikat), "niepoprawny argument CLI '%s'", arg);
                    return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
                }
                memcpy(kopia_klucza, arg + 2, dl);
                kopia_klucza[dl] = '\0';
                klucz = kopia_klucza;
                wartosc = rownosc + 1;
            } else {
                klucz = arg + 2;
                if (klucz[0] == '\0' || i + 1 >= argc) {
                    snprintf(komunikat, sizeof(komunikat), "brak wartosci po argumencie '%s'", arg);
                    return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
                }
                wartosc = argv[++i];
            }
        } else {
            snprintf(komunikat, sizeof(komunikat), "nieznany argument CLI '%s'", arg);
            return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
        }

        if (ustaw_parametr(konf, klucz, wartosc, 0) != BLAD_BRAK) {
            return BLAD_NIEPRAWIDLOWY_ARGUMENT;
        }
    }

    return BLAD_BRAK;
}

int sprawdz_limit_procesow(int wymagane_procesy)
{
    struct rlimit limit;
    char komunikat[ROZMIAR_BUFORA_KOMUNIKATU];

    if (wymagane_procesy <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wymagana liczba procesow musi byc dodatnia");
    }

    if (getrlimit(RLIMIT_NPROC, &limit) != 0) {
        zglos_blad_systemowy("getrlimit(RLIMIT_NPROC)");
        return BLAD_SYSTEMOWY;
    }

    if (limit.rlim_cur != RLIM_INFINITY && (unsigned long long)wymagane_procesy > (unsigned long long)limit.rlim_cur) {
        snprintf(komunikat, sizeof(komunikat), "wymagane %d procesow przekracza limit systemowy RLIMIT_NPROC (%llu)", wymagane_procesy, (unsigned long long)limit.rlim_cur);
        return zglos_wyjatek(BLAD_LIMIT_PRZEKROCZONY, komunikat);
    }

    return BLAD_BRAK;
}

int waliduj_konfiguracje(const KonfiguracjaSymulacji *konf)
{
    long long miejsca_razem;
    double suma_gongow;
    int blad;

    if (konf == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik konfiguracji jest NULL");
    }

    if (konf->liczba_miejsc_parteru <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "liczba_miejsc_parteru (P) musi byc wieksza od 0");
    }

    if (konf->liczba_miejsc_parteru % LICZBA_RZEDOW_PARTERU != 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "liczba_miejsc_parteru (P) musi byc podzielna przez 12");
    }

    if (konf->liczba_miejsc_balkonu < 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "liczba_miejsc_balkonu (B) nie moze byc ujemna");
    }

    if (konf->liczba_loz <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "liczba_loz musi byc wieksza od 0");
    }

    if (konf->liczba_miejsc_w_lozy <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "liczba_miejsc_w_lozy musi byc wieksza od 0");
    }

    miejsca_razem = (long long)konf->liczba_miejsc_parteru
        + (long long)konf->liczba_miejsc_balkonu
        + (long long)konf->liczba_loz * (long long)konf->liczba_miejsc_w_lozy;
    if (miejsca_razem <= 0 || miejsca_razem > MAKS_LICZBA_MIEJSC) {
        return zglos_wyjatek(BLAD_LIMIT_PRZEKROCZONY, "laczna liczba miejsc na sali przekracza dopuszczalny limit");
    }

    if (konf->liczba_klientow <= 0 || konf->liczba_klientow > MAKS_LICZBA_KLIENTOW) {
        return zglos_wyjatek(BLAD_LIMIT_PRZEKROCZONY, "liczba_klientow musi miescic sie w dozwolonym zakresie");
    }

    if (konf->timeout_rezerwacji_s <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "timeout_rezerwacji_s musi byc wiekszy od 0");
    }

    if (konf->prog_duzej_puli_posrednika <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "prog_duzej_puli_posrednika musi byc wiekszy od 0");
    }

    if (konf->skala_czasu_ms <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "skala_czasu_ms musi byc wieksza od 0");
    }

    if (!isfinite(konf->cena_parter) || konf->cena_parter <= 0.0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "cena_parter musi byc dodatnia");
    }

    if (!isfinite(konf->cena_balkon) || konf->cena_balkon <= 0.0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "cena_balkon musi byc dodatnia");
    }

    if (!isfinite(konf->cena_loza) || konf->cena_loza <= 0.0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "cena_loza musi byc dodatnia");
    }

    blad = sprawdz_procent(konf->procent_zwrotow_kasa, "procent_zwrotow_kasa");
    if (blad != BLAD_BRAK) {
        return blad;
    }

    blad = sprawdz_procent(konf->procent_odsprzedazy_posrednik, "procent_odsprzedazy_posrednik");
    if (blad != BLAD_BRAK) {
        return blad;
    }

    if (konf->procent_zwrotow_kasa + konf->procent_odsprzedazy_posrednik > 100.0 + TOLERANCJA_SUMY_PROCENTOW) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "suma procent_zwrotow_kasa i procent_odsprzedazy_posrednik nie moze przekraczac 100");
    }

    blad = sprawdz_procent(konf->procent_szukajacych_posrednika, "procent_szukajacych_posrednika");
    if (blad != BLAD_BRAK) {
        return blad;
    }

    blad = sprawdz_procent(konf->procent_gong_1, "procent_gong_1");
    if (blad != BLAD_BRAK) {
        return blad;
    }

    blad = sprawdz_procent(konf->procent_gong_2, "procent_gong_2");
    if (blad != BLAD_BRAK) {
        return blad;
    }

    blad = sprawdz_procent(konf->procent_gong_3, "procent_gong_3");
    if (blad != BLAD_BRAK) {
        return blad;
    }

    suma_gongow = konf->procent_gong_1 + konf->procent_gong_2 + konf->procent_gong_3;
    if (fabs(suma_gongow - 100.0) > TOLERANCJA_SUMY_PROCENTOW) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "suma procent_gong_1, procent_gong_2 i procent_gong_3 musi wynosic 100");
    }

    if (konf->sciezka_logu[0] == '\0') {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "sciezka_logu nie moze byc pusta");
    }

    if (konf->liczba_klientow > INT_MAX - LICZBA_PROCESOW_STALYCH) {
        return zglos_wyjatek(BLAD_LIMIT_PRZEKROCZONY, "przepelnienie podczas obliczania liczby procesow");
    }

    return sprawdz_limit_procesow(konf->liczba_klientow + LICZBA_PROCESOW_STALYCH);
}
