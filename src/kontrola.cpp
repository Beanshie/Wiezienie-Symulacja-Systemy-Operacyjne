#include "common.h"

volatile sig_atomic_t g_koniec = 0;
volatile sig_atomic_t g_blokada_odwiedzin = 0;

struct ZasobyKontrola
{
    int shm_id = -1;
    int sem_id = -1;
    int msg_kontrola_id = -1;
    int msg_magazyn_id = -1;
    PamiecDzielona *shm = nullptr;
};

// Handler sygnalow POSIX - ustawia wylacznie flagi (async-signal-safe)
void obsluz_sygnal(int sig)
{
    if (sig == SIGTERM)
        g_koniec = 1;
    else if (sig == SIGUSR1)
        g_blokada_odwiedzin = 1;
}

// Rejestruje SIGTERM i SIGUSR1 bez SA_RESTART, aby msgrcv przerywalo sie z EINTR
void rejestruj_sygnaly()
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluz_sygnal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sprawdz_blad(sigaction(SIGTERM, &sa, nullptr), "sigaction SIGTERM kontrola");
    sprawdz_blad(sigaction(SIGUSR1, &sa, nullptr), "sigaction SIGUSR1 kontrola");
}

// Odpina pamiec dzielona (IPC_RMID wykonuje wylacznie Dyrektor)
void odlacz_ipc(ZasobyKontrola &ipc)
{
    if (ipc.shm != nullptr && ipc.shm != reinterpret_cast<PamiecDzielona *>(-1))
    {
        if (shmdt(ipc.shm) == -1)
            perror("Blad shmdt kontrola");
        ipc.shm = nullptr;
    }
}

// Podpina sie do istniejacych zasobow IPC oraz kolejki Magazynu (bez IPC_CREAT)
ZasobyKontrola podlacz_ipc()
{
    ZasobyKontrola ipc;
    ipc.shm_id = shmget(generuj_klucz(FTOK_SHM), sizeof(PamiecDzielona), 0600);
    sprawdz_blad(ipc.shm_id, "shmget kontrola");
    void *wsk = shmat(ipc.shm_id, nullptr, 0);
    if (wsk == reinterpret_cast<void *>(-1))
        sprawdz_blad(-1, "shmat kontrola");
    ipc.shm = static_cast<PamiecDzielona *>(wsk);
    ipc.sem_id = semget(generuj_klucz(FTOK_SEM), LICZBA_SEMAFOROW, 0600);
    if (ipc.sem_id == -1)
    {
        perror("semget kontrola");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    ipc.msg_kontrola_id = msgget(generuj_klucz(FTOK_MSG_KONTROLA), 0600);
    if (ipc.msg_kontrola_id == -1)
    {
        perror("msgget kontrola");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    ipc.msg_magazyn_id = msgget(generuj_klucz(FTOK_MSG_MAGAZYN), 0600);
    if (ipc.msg_magazyn_id == -1)
    {
        perror("msgget magazyn z kontroli");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    return ipc;
}

// Migawka stanu czasu, blokady i szukanego wieznia odczytana pod SEM_SHM
struct StanKontroli
{
    int dzien_tyg = 0;
    int godzina = 0;
    bool blokada_odwiedzin = false;
    bool znaleziony = false;
    int pietro = 0;
    bool w_izolatce = false;
};

// Wysyla komunikat nieblokujaco (IPC_NOWAIT chroni przed zawieszeniem przy zniknieciu odbiorcy)
void wyslij_komunikat(int msg_id, const Komunikat &msg, const char *etykieta)
{
    while (msgsnd(msg_id, &msg, ROZMIAR_KOMUNIKATU, IPC_NOWAIT) == -1)
    {
        if (errno == EINTR)
            continue;
        if (errno != EIDRM && errno != EINVAL)
            perror(etykieta);
        break;
    }
}

// Sprawdza prefix bez rozrozniania wielkosci liter ASCII (unsigned char unika UB)
bool pasuje_fraza_ci(const char *tekst, const char *fraza)
{
    for (size_t i = 0; fraza[i] != '\0'; i++)
    {
        if (tekst[i] == '\0')
            return false;
        unsigned char a = static_cast<unsigned char>(tekst[i]);
        unsigned char b = static_cast<unsigned char>(fraza[i]);
        if (a >= 'A' && a <= 'Z')
            a += 32;
        if (b >= 'A' && b <= 'Z')
            b += 32;
        if (a != b)
            return false;
    }
    return true;
}

// Zbiera znalezione niebezpieczne przedmioty po przecinku i zwraca ich liczbe
int wykryj_niebezpieczne(const char *tekst, char *wynik, size_t rozmiar)
{
    static const char *PRZEDMIOTY[] = {
        "noz", "bron", "pistolet", "ostrz", "narkotyk",
        "alkohol", "telefon", "brzeszczot", "mlotek", "szklo"};
    wynik[0] = '\0';
    int liczba = 0;

    for (const char *fraza : PRZEDMIOTY)
    {
        bool trafienie = false;
        for (const char *p = tekst; *p != '\0'; p++)
            if (pasuje_fraza_ci(p, fraza))
            {
                trafienie = true;
                break;
            }
        if (!trafienie)
            continue;

        size_t zajete = strlen(wynik);
        // 3 bajty rezerwy na separator ", " i '\0'
        if (zajete == 0)
            snprintf(wynik, rozmiar, "%s", fraza);
        else if (zajete + 3 < rozmiar)
            snprintf(wynik + zajete, rozmiar - zajete, ", %.*s",
                     static_cast<int>(rozmiar - zajete - 3), fraza);
        liczba++;
    }
    return liczba;
}

// Kopiuje tresc listu i maskuje zakazane frazy znakami '*' (zwraca liczbe zmian)
int ocenzuruj_tresc(const char *we, char *wy, size_t rozmiar)
{
    static const char *ZAKAZANE[] = {
        "ucieczk", "przemyt", "lapowk", "gryps", "kontraband", "bron", "noz"};
    snprintf(wy, rozmiar, "%s", we);
    int liczba = 0;

    for (const char *fraza : ZAKAZANE)
    {
        size_t dl = strlen(fraza);
        for (char *p = wy; *p != '\0'; p++)
        {
            if (pasuje_fraza_ci(p, fraza))
            {
                memset(p, '*', dl);
                liczba++;
                p += dl - 1;
            }
        }
    }
    return liczba;
}

// Zwraca true w dni widzen (Wt, Czw, Sob, Nd) w godzinach 14:00-16:59
bool czy_pora_widzen(int dzien_tyg, int godzina)
{
    bool dzien_ok = (dzien_tyg == 1 || dzien_tyg == 3 || dzien_tyg == 5 || dzien_tyg == 6);
    return dzien_ok && godzina >= 14 && godzina < 17;
}

// Pobiera migawke SHM pod SEM_SHM; zwraca false, gdy SIGTERM przerwie oczekiwanie
bool pobierz_stan_wieznia(const ZasobyKontrola &ipc, pid_t pid_wieznia, StanKontroli &stan)
{
    stan = StanKontroli{};
    while (!semafor_op(ipc.sem_id, SEM_SHM, -1))
        if (g_koniec)
            return false;

    stan.dzien_tyg = ipc.shm->dzien_tygodnia;
    stan.godzina = ipc.shm->godzina;
    stan.blokada_odwiedzin = ipc.shm->blokada_odwiedzin;
    for (int i = 0; pid_wieznia > 0 && i < MAX_WIEZNIOW; i++)
    {
        if (ipc.shm->wiezniowie[i].aktywny && ipc.shm->wiezniowie[i].pid == pid_wieznia)
        {
            stan.znaleziony = true;
            stan.pietro = ipc.shm->wiezniowie[i].pietro;
            stan.w_izolatce = ipc.shm->wiezniowie[i].w_izolatce;
            break;
        }
    }
    // Muteks zwalniamy przed ewentualnym loguj(), zeby nie trzymac dwoch semaforow naraz
    while (!semafor_op(ipc.sem_id, SEM_SHM, 1))
    {
    }
    return true;
}

// Tymczasowy punkt wejscia procesu kontroli do weryfikacji podpiecia IPC
int main()
{
    rejestruj_sygnaly();
    ZasobyKontrola ipc = podlacz_ipc();
    loguj(ipc.sem_id, ipc.shm, "KONTROLA", "Start procesu kontroli bezpieczenstwa");
    while (!g_koniec)
        pause();
    loguj(ipc.sem_id, ipc.shm, "KONTROLA", "Koniec pracy kontroli bezpieczenstwa");
    odlacz_ipc(ipc);
    return 0;
}