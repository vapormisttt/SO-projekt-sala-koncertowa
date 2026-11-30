# Temat 14 – Koncert

## Struktura sali koncertowej

Sala koncertowa podzielona jest na stałe strefy:

- **Parter:** Centralna, najniższa część widowni – `P` miejsc, 12 rzędów, w każdym rzędzie `P/12` miejsc.
- **Balkony i loże:** `B` miejsc na balkonach, 10 lóż `L` po cztery miejsca w każdej.
- **Foyer:** Przestrzeń wokół sali (korytarze, szatnie, bufety), która stanowi śluzę akustyczną oddzielającą salę od hałasów z zewnątrz.

Łącznie na sali może pomieścić się maksymalnie `N` osób:

`N = P + B + 10 * L`

---

## System rezerwacji biletów

Na sali zaplanowano w określonym terminie koncert muzyki klasycznej. Z wyprzedzeniem uruchomiono system rezerwacji biletów oparty o dwa mechanizmy:

- **Czasowej rezerwacji (Timeout):** Gdy klient wybiera bilet, proces rezerwuje go tymczasowo na czas `Ti` (np. 15 minut). Wykorzystuje się tu liczniki czasu (*timers*) lub osobny wątek czyszczący. Jeśli klient nie opłaci biletu w tym czasie, proces wysyła sygnał/komunikat, który zwalnia blokadę i przywraca status „wolne”.
- **Wydajności (Blokowanie drobnoziarniste):** Zamiast blokować całą bazę danych (całą salę), blokuje się pojedyncze miejsca (fotele) lub poszczególne loże. Dzięki temu wielu użytkowników może kupować bilety jednocześnie, o ile nie wybierają dokładnie tego samego fotela.

### Zwroty i odsprzedaż biletów

- Klient może zrezygnować z już zakupionego biletu i zwrócić go do kasy **do 24 godzin** przed terminem rozpoczęcia koncertu – w takiej sytuacji płaci **10% prowizji**.
- Po tym czasie bilet może jedynie odsprzedać **pośrednikowi**, który pobiera **50% prowizji**.
- Pośrednik/spekulant może odsprzedać klientom bilet bezpośrednio przed koncertem:
  - jeżeli na sali są wolne miejsca – po cenie **niższej** niż w kasie,
  - jeżeli sala jest wypełniona – po cenie **wyższej**.

---

## Przebieg wejścia na koncert i system sygnałów

Klienci pojawiają się przed samym koncertem w losowych momentach czasu. Ci, którzy mają zakupiony wcześniej bilet, wchodzą do foyer (kontrola biletu), idą do szatni (otrzymują żeton z numerem) i czekają na sygnał dźwiękowy wzywający widzów do zajęcia miejsc w sali koncertowej.

Stosuje się powtarzalny system trzech sygnałów, z których każdy ma swoje konkretne znaczenie dla publiczności:

1. **Pierwszy sygnał (gong)** – pojawia się na około 10–15 minut przed rozpoczęciem koncertu. To znak, że należy powoli dokończyć rozmowy, odłożyć napoje i skierować się w stronę odpowiedniego wejścia na salę (ok. 90%).
2. **Drugi sygnał** – emitowany na około 5 minut przed startem. Ostrzega, że czas na wejście do sali ucieka i należy bezzwłocznie zająć swoje miejsce. W tym momencie obsługa zaczyna zamykać pierwsze drzwi (ok. 9,99%).
3. **Trzeci sygnał** – ostateczny dźwięk obwieszczający rozpoczęcie wydarzenia. Drzwi sali zostają zamknięte. Osoby, które nie zdążyły wejść na salę, opuszczają budynek (ok. 0,01%).

---

## Zakup przed koncertem i działanie pośrednika

Część klientów udaje się do kasy w celu ewentualnego zakupienia biletu. Jeżeli w kasie nie ma biletów, część z nich „szuka” pośrednika i próbuje u niego zakupić bilet.

Jeżeli pośrednik posiada dużo (?) biletów:
- po **pierwszym gongu** obniża ich cenę o **10%**,
- po **drugim gongu** o dalsze **40%**,
- po **trzecim gongu** rozdaje bilety „za darmo” klientom, którzy chcą je jeszcze nabyć (lub klienci bez biletu rezygnują z zakupu i odchodzą).

---

## Polecenia Dyrektora

- **Sygnał 1:** Kasa przestaje sprzedawać bilety.
- **Sygnał 2:** Szatnia przestaje przyjmować odzież wierzchnią/bagaż.
- **Sygnał 3:** Wszyscy klienci/publiczność natychmiast opuszczają budynek.

---

## Zadanie do wykonania

Napisz procedury:
- `Dyrektor`
- `Rezerwacja`
- `Kasa`
- `Pracownik kontroli`
- `Pracownik szatni`
- `Pośrednik`
- `Klient`

symulujące działanie sali koncertowej. Raport z przebiegu symulacji (logi) należy zapisać w pliku (lub plikach) tekstowym.
