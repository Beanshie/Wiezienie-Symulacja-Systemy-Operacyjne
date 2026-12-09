#pragma once

#include <sys/types.h>
#include <sys/ipc.h>
#include <cstdio>
#include <cstdlib>

// Liczba cel
constexpr int P1_CELE_6OS = 10;
constexpr int P1_CELE_4OS = 5;
constexpr int P2_CELE_6OS = 10;
constexpr int P2_CELE_4OS = 5;
constexpr int P3_CELE_2OS = 30;
constexpr int P3_CELE_1OS = 10;

// Wyliczone pojemności pięter
constexpr int P1_LICZBA_CEL = P1_CELE_6OS + P1_CELE_4OS; // 15
constexpr int P2_LICZBA_CEL = P2_CELE_6OS + P2_CELE_4OS; // 15
constexpr int P3_LICZBA_CEL = P3_CELE_2OS + P3_CELE_1OS; // 40

constexpr int P1_POJEMNOSC = P1_CELE_6OS * 6 + P1_CELE_4OS * 4; // 80
constexpr int P2_POJEMNOSC = P2_CELE_6OS * 6 + P2_CELE_4OS * 4; // 80
constexpr int P3_POJEMNOSC = P3_CELE_2OS * 2 + P3_CELE_1OS * 1; // 70

constexpr int MAX_WIEZNIOW = P1_POJEMNOSC + P2_POJEMNOSC + P3_POJEMNOSC; // 230
constexpr int LICZBA_IZOLATEK = 2;
constexpr int POJEMNOSC_SALI_WIDZEN = 10;
constexpr int DOMYSLNY_MAX_PROCESOW = 300;

// Parametry do generowania kluczy IPC przez ftok()
constexpr const char *FTOK_SCIEZKA = "Makefile";
constexpr char FTOK_SHM = 'P';          // Pamięć dzielona
constexpr char FTOK_SEM = 'S';          // Zestaw semaforów
constexpr char FTOK_MSG_KONTROLA = 'K'; // Kolejka do Kontroli bezpieczeństwa
constexpr char FTOK_MSG_MAGAZYN = 'M';  // Kolejka do Magazynu
constexpr char FTOK_MSG_KUCHARZ = 'C';  // Kolejka do Kucharza

inline key_t generuj_klucz(char id_projektu)
{
    key_t klucz = ftok(FTOK_SCIEZKA, id_projektu);
    if (klucz == -1)
    {
        perror("Blad ftok");
        exit(EXIT_FAILURE);
    }
    return klucz;
}
