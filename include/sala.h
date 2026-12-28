#ifndef SALA_H
#define SALA_H

#include "struktury_ipc.h"

int inicjalizuj_blokady_miejsc(PamiecDzielona *pam);
int zniszcz_blokady_miejsc(PamiecDzielona *pam);
int sprobuj_zablokowac_fotel(PamiecDzielona *pam, int id_miejsca);
int zablokuj_fotel(PamiecDzielona *pam, int id_miejsca);
int odblokuj_fotel(PamiecDzielona *pam, int id_miejsca);
int sprobuj_zablokowac_loze(PamiecDzielona *pam, int id_lozy);
int odblokuj_loze(PamiecDzielona *pam, int id_lozy);

int inicjalizuj_sale(PamiecDzielona *pam, const KonfiguracjaSymulacji *konf);
int oblicz_rzad_i_numer_miejsca(int indeks_parteru, int miejsca_na_rzad, int *rzad, int *numer);
int oblicz_liczbe_wolnych_miejsc(const PamiecDzielona *pam);
int czy_sala_pelna(const PamiecDzielona *pam);
int znajdz_wolne_miejsce_w_strefie(const PamiecDzielona *pam, StrefaSali strefa);
double pobierz_cene_bazowa_strefy(const KonfiguracjaSymulacji *konf, StrefaSali strefa);

#endif
