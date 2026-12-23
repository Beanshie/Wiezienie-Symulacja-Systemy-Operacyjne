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

int main()
{
    return 0;
}