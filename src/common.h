#pragma once

#include <sys/types.h>
#include <sys/ipc.h>
#include <cstdio>
#include <cstdlib>
#include <sys/shm.h>
#include <sys/sem.h>
#include <sys/msg.h>
#include <unistd.h>
#include <cerrno>
#include <fcntl.h>
#include <cstdarg>
#include <cstring>
#include <climits>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>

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

struct Cela
{
    int pojemnosc;
    int zajete;
};

struct RekordWieznia
{
    bool aktywny;
    pid_t pid;
    int pietro;
    int nr_celi;
    int nagrody;
    bool zakaz_kantyny;
    bool w_izolatce;
};

struct PamiecDzielona
{
    // Zegar wirtualny
    int dzien_symulacji;
    int dzien_tygodnia; // 0 = Poniedziałek ... 6 = Niedziela
    int godzina;
    int minuta;

    // Flagi sterujące i sygnały 1-3
    bool symulacja_trwa;
    bool blokada_odwiedzin; // Sygnał 1 (SIGUSR1)
    bool blokada_kantyny;   // Sygnał 2 (SIGUSR2)
    bool ewakuacja;         // Sygnał 3 (SIGRTMIN)

    // PID-y obsługi i grupa procesów więźniów
    pid_t pid_dyrektor;
    pid_t pid_kontrola;
    pid_t pid_magazyn;
    pid_t pid_kucharz;
    pid_t pgid_wiezniowie;

    // Stan cel, izolatek i liczniki procesów
    Cela cele_p1[P1_LICZBA_CEL];
    Cela cele_p2[P2_LICZBA_CEL];
    Cela cele_p3[P3_LICZBA_CEL];
    int zajete_izolatki;
    int aktywni_na_pietrze[3]; // Indeksy 0, 1, 2 dla pięter 1, 2, 3
    int aktywne_procesy;

    // Rejestr osadzonych
    RekordWieznia wiezniowie[MAX_WIEZNIOW];
};

// Indeksy semaforów w tablicy Systemu V
enum Semafor
{
    SEM_SHM = 0,         // Muteks dostępu do pamięci dzielonej (start: 1)
    SEM_LOG = 1,         // Muteks zapisu do pliku raportu (start: 1)
    SEM_SALA_WIDZEN = 2, // Semafor sali widzeń (start: 10)
    SEM_TEL_P1 = 3,      // Linia telefoniczna 1. piętra (start: 1)
    SEM_TEL_P2 = 4,      // Linia telefoniczna 2. piętra (start: 1)
    SEM_EWAK_P2 = 5,     // Bramka ewakuacji dla 2. piętra (start: 0)
    SEM_EWAK_P3 = 6,     // Bramka ewakuacji dla 3. piętra (start: 0)
    LICZBA_SEMAFOROW     // Automatyczny rozmiar tablicy semaforów (7)
};

// Struktura komunikatu do kolejek Systemu V (msgsnd / msgrcv)
struct Komunikat
{
    long mtype;        // Typ komunikatu (musi być > 0)
    pid_t nadawca_pid; // PID procesu wysyłającego zgłoszenie
    int cel_id;        // Indeks lub PID więźnia, którego dotyczy sprawa
    int typ_zdarzenia; // Kod akcji (np. depozyt, zakupy, paczka, list, kontrola)
    char opis[128];    // Dodatkowe dane tekstowe (bez std::string)
};

// Rozmiar danych komunikatu bez wymaganego pola long mtype
constexpr size_t ROZMIAR_KOMUNIKATU = sizeof(Komunikat) - sizeof(long);

// Typy komunikatow (mtype) dla kolejki Kucharza
enum TypMsgKucharz : long
{
    MTYPE_KUCHARZ_STER = 1,     // od Dyrektora (wyzszy priorytet)
    MTYPE_KUCHARZ_PROSBA = 2,   // prosby o posilek od wiezniow
    MTYPE_KUCHARZ_ODP_BASE = 10 // odpowiedz: MTYPE_KUCHARZ_ODP_BASE + pid
};

// Kody zdarzen (typ_zdarzenia) w kolejce Kucharza
enum AkcjaKucharz
{
    KUCHARZ_START_POSILKU = 1,  // cel_id = nr posilku (1..3)
    KUCHARZ_KONIEC_POSILKU = 2, // cel_id = nr posilku (1..3)
    KUCHARZ_ZAMKNIJ = 3,
    KUCHARZ_PROSBA_STD = 4, // cel_id = pietro (1..3) lub CEL_IZOLATKA
    KUCHARZ_PROSBA_ALT = 5, // cel_id = pietro (1..3) lub CEL_IZOLATKA
    KUCHARZ_ODP_WYDANO = 6,
    KUCHARZ_ODP_BRAK = 7,
    KUCHARZ_ODP_ZAMKNIETY = 8
};

constexpr int CEL_IZOLATKA = 0; // wartosc cel_id dla dostawy do izolatki

// Typy komunikatow (mtype) dla kolejki Magazynu
enum TypMsgMagazyn : long
{
    MTYPE_MAGAZYN_STER = 1,     // od Dyrektora (wyzszy priorytet)
    MTYPE_MAGAZYN_PROSBA = 2,   // zgloszenia od wiezniow i kontroli
    MTYPE_MAGAZYN_ODP_BASE = 10 // odpowiedz: MTYPE_MAGAZYN_ODP_BASE + pid
};

// Kody zdarzen (typ_zdarzenia) w kolejce Magazynu
enum AkcjaMagazyn
{
    MAGAZYN_ZAMKNIJ = 1,
    MAGAZYN_DEPOZYT = 2,    // opis = rzeczy osobiste
    MAGAZYN_KONFISKATA = 3, // cel_id = PID wieznia, opis = przedmiot
    MAGAZYN_ZAKUPY = 4,     // opis = nazwa towaru
    MAGAZYN_ZWROT = 5,
    MAGAZYN_ODP_OK = 6,
    MAGAZYN_ODP_BLOKADA = 7,   // globalna blokada kantyny (SIGUSR2)
    MAGAZYN_ODP_ZAKAZ_IND = 8, // zakaz indywidualny lub izolatka
    MAGAZYN_ODP_BRAK = 9       // brak miejsca, depozytu lub wpisu w SHM
};

// Typy komunikatow (mtype) dla kolejki Kontroli bezpieczenstwa
enum TypMsgKontrola : long
{
    MTYPE_KONTROLA_STER = 1,     // od Dyrektora (wyzszy priorytet)
    MTYPE_KONTROLA_PROSBA = 2,   // zgloszenia od wiezniow i gosci
    MTYPE_KONTROLA_ODP_BASE = 10 // odpowiedz: MTYPE_KONTROLA_ODP_BASE + pid
};

// Kody zdarzen (typ_zdarzenia) w kolejce Kontroli
enum AkcjaKontrola
{
    KONTROLA_ZAMKNIJ = 1,
    KONTROLA_WIEZIEN = 2,     // opis = wnoszone rzeczy wieznia
    KONTROLA_GOSC_WIZYTA = 3, // cel_id = PID wieznia, opis = rzeczy goscia
    KONTROLA_PACZKA = 4,      // cel_id = PID wieznia, opis = zawartosc
    KONTROLA_LIST_PRZYCH = 5, // cel_id = PID wieznia, opis = tresc listu
    KONTROLA_LIST_WYCH = 6,   // nadawca_pid = PID wieznia, opis = tresc listu
    KONTROLA_ODP_OK = 7,
    KONTROLA_ODP_KONFISKATA = 8,
    KONTROLA_ODP_OCENZUROWANO = 9,
    KONTROLA_ODP_BLOKADA = 10, // globalna blokada odwiedzin (SIGUSR1)
    KONTROLA_ODP_ODRZUT = 11   // poza godz., przemyt, zle pietro lub brak wieznia
};

// Deklaracje wspólnych funkcji z src/common.cpp
void sprawdz_blad(int wynik, const char *komunikat);
bool semafor_op(int sem_id, int nr_semafora, short operacja);
void loguj(int sem_id, const PamiecDzielona *shm, const char *rola, const char *format, ...);
key_t generuj_klucz(char id_projektu);