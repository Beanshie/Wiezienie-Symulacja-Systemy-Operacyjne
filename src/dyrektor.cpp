#include "common.h"

// Domyślne ustawienia symulacji (używane, gdy flaga nie została podana)
struct Konfiguracja
{
    int days = 3;
    int tick = 1000000;
    int max_inmates = MAX_WIEZNIOW;
    int test = 0; // 0 = tryb normalny, 1..5 = scenariusz testowy
};

// Bezpieczna konwersja C-stringa z argv na int (wyłapuje śmieci i przepełnienia)
int parsuj_liczbe(const char *tekst, const char *nazwa_flagi)
{
    char *koniec = nullptr;
    errno = 0;                                 // reset przed strtol, bo sukces nie czyści errno
    long wartosc = strtol(tekst, &koniec, 10); // podstawa 10 = system dziesiętny

    // Błąd: poza zakresem long/int, brak cyfr (np. "abc" / "") lub śmieci po liczbie (np. "5a")
    if (errno != 0 || koniec == tekst || *koniec != '\0' ||
        wartosc < INT_MIN || wartosc > INT_MAX)
    {
        fprintf(stderr, "Blad: niepoprawna liczba '%s' dla parametru %s\n", tekst, nazwa_flagi);
        exit(EXIT_FAILURE);
    }
    return static_cast<int>(wartosc);
}

// Wczytuje i waliduje argumenty linii poleceń
Konfiguracja parsuj_argumenty(int argc, char *argv[])
{
    Konfiguracja konf;

    // Start od i = 1, bo argv[0] to nazwa samego programu
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--days") == 0)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "Blad: brak wartosci po fladze --days\n");
                exit(EXIT_FAILURE);
            }
            konf.days = parsuj_liczbe(argv[i + 1], "--days");
            if (konf.days < 1)
            {
                fprintf(stderr, "Blad: --days musi byc >= 1\n");
                exit(EXIT_FAILURE);
            }
            i++; // pomijamy wczytaną wartość w kolejnym obrocie pętli
        }
        else if (strcmp(argv[i], "--tick") == 0)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "Blad: brak wartosci po fladze --tick\n");
                exit(EXIT_FAILURE);
            }
            konf.tick = parsuj_liczbe(argv[i + 1], "--tick");
            if (konf.tick < 1000)
            {
                fprintf(stderr, "Blad: --tick musi byc >= 1000 us\n");
                exit(EXIT_FAILURE);
            }
            i++;
        }
        else if (strcmp(argv[i], "--max-inmates") == 0)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "Blad: brak wartosci po fladze --max-inmates\n");
                exit(EXIT_FAILURE);
            }
            konf.max_inmates = parsuj_liczbe(argv[i + 1], "--max-inmates");
            if (konf.max_inmates < 1 || konf.max_inmates > MAX_WIEZNIOW)
            {
                fprintf(stderr, "Blad: --max-inmates musi byc w zakresie 1..%d\n", MAX_WIEZNIOW);
                exit(EXIT_FAILURE);
            }
            i++;
        }
        else if (strcmp(argv[i], "--test") == 0)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "Blad: brak wartosci po fladze --test\n");
                exit(EXIT_FAILURE);
            }
            if (konf.test != 0) // blokada podania np. --test 1 --test 2 naraz
            {
                fprintf(stderr, "Blad: mozna podac tylko jeden parametr --test\n");
                exit(EXIT_FAILURE);
            }
            konf.test = parsuj_liczbe(argv[i + 1], "--test");
            if (konf.test < 1 || konf.test > 5)
            {
                fprintf(stderr, "Blad: --test musi byc w zakresie 1..5\n");
                exit(EXIT_FAILURE);
            }
            i++;
        }
        else
        {
            fprintf(stderr, "Blad: nieznana flaga '%s'\n", argv[i]);
            exit(EXIT_FAILURE);
        }
    }

    return konf;
}

int main(int argc, char *argv[])
{
    Konfiguracja konf = parsuj_argumenty(argc, argv);
    printf("Start: days=%d, tick=%d, max_inmates=%d, test=%d\n",
           konf.days, konf.tick, konf.max_inmates, konf.test);
    return 0;
}