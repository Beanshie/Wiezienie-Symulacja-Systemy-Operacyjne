#include "common.h"

volatile sig_atomic_t g_koniec = 0;

struct ZasobyKucharz
{
    int shm_id = -1;
    int sem_id = -1;
    int msg_kucharz_id = -1;
    PamiecDzielona *shm = nullptr;
};

// Handler SIGTERM ustawia wylacznie flage zakonczenia
void obsluz_sygnal(int sig)
{
    if (sig == SIGTERM)
        g_koniec = 1;
}

// Rejestruje SIGTERM bez SA_RESTART, zeby przerwac blokujace wywolania z EINTR
void rejestruj_sygnaly()
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluz_sygnal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sprawdz_blad(sigaction(SIGTERM, &sa, nullptr), "sigaction kucharz");
}

// Odpina pamiec dzielona (IPC_RMID wykonuje tylko Dyrektor)
void odlacz_ipc(ZasobyKucharz &ipc)
{
    if (ipc.shm != nullptr && ipc.shm != reinterpret_cast<PamiecDzielona *>(-1))
    {
        if (shmdt(ipc.shm) == -1)
            perror("Blad shmdt kucharz");
        ipc.shm = nullptr;
    }
}

// Podpina sie do istniejacych zasobow IPC utworzonych przez Dyrektora
ZasobyKucharz podlacz_ipc()
{
    ZasobyKucharz ipc;
    ipc.shm_id = shmget(generuj_klucz(FTOK_SHM), sizeof(PamiecDzielona), 0600);
    sprawdz_blad(ipc.shm_id, "shmget kucharz");
    void *wsk = shmat(ipc.shm_id, nullptr, 0);
    if (wsk == reinterpret_cast<void *>(-1))
        sprawdz_blad(-1, "shmat kucharz");
    ipc.shm = static_cast<PamiecDzielona *>(wsk);
    ipc.sem_id = semget(generuj_klucz(FTOK_SEM), LICZBA_SEMAFOROW, 0600);
    if (ipc.sem_id == -1)
    {
        perror("semget kucharz");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    ipc.msg_kucharz_id = msgget(generuj_klucz(FTOK_MSG_KUCHARZ), 0600);
    if (ipc.msg_kucharz_id == -1)
    {
        perror("msgget kucharz");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    return ipc;
}

// Stan aktualnie wydawanego posilku (nr: 1=sniadanie, 2=obiad, 3=kolacja)
struct StanPosilku
{
    bool aktywny = false;
    int nr_posilku = 0;
    int porcje_std = 0;
    int porcje_alt = 0;
    int wydane_std = 0;
    int wydane_alt = 0;
};

// Zwraca nazwe posilku na podstawie numeru (1..3)
const char *nazwa_posilku(int nr)
{
    if (nr == 1)
        return "sniadanie";
    if (nr == 2)
        return "obiad";
    if (nr == 3)
        return "kolacja";
    return "nieznany";
}

// Wysyla odpowiedz do wieznia bez blokowania Kucharza (IPC_NOWAIT)
void wyslij_odpowiedz(int msg_id, const Komunikat &odp)
{
    while (msgsnd(msg_id, &odp, ROZMIAR_KOMUNIKATU, IPC_NOWAIT) == -1)
    {
        if (errno == EINTR)
            continue;
        if (errno != EIDRM && errno != EINVAL)
            perror("msgsnd odpowiedz kucharz");
        break;
    }
}

// Zamyka biezacy posilek i loguje liczbe niewykorzystanych porcji
void wyczysc_posilek(const ZasobyKucharz &ipc, StanPosilku &stan)
{
    if (!stan.aktywny)
        return;

    loguj(ipc.sem_id, ipc.shm, "KUCHARZ",
          "Koniec posilku (%s): wydano std=%d alt=%d, wyczyszczono std=%d alt=%d",
          nazwa_posilku(stan.nr_posilku), stan.wydane_std, stan.wydane_alt,
          stan.porcje_std, stan.porcje_alt);
    stan = StanPosilku{};
}

// Przygotowuje nowa pule porcji diety standardowej i alternatywnej
void rozpocznij_posilek(const ZasobyKucharz &ipc, StanPosilku &stan, int nr_posilku)
{
    if (stan.aktywny)
        wyczysc_posilek(ipc, stan);

    stan.aktywny = true;
    stan.nr_posilku = nr_posilku;
    stan.porcje_std = MAX_WIEZNIOW;
    stan.porcje_alt = (MAX_WIEZNIOW / 4) + 1;
    stan.wydane_std = 0;
    stan.wydane_alt = 0;

    loguj(ipc.sem_id, ipc.shm, "KUCHARZ",
          "Start posilku (%s): przygotowano std=%d alt=%d",
          nazwa_posilku(nr_posilku), stan.porcje_std, stan.porcje_alt);
}

// Obsluguje prosbe wieznia o posilek (stolowka P1/P2, dostawa P3 lub izolatka)
void obsluz_prosbe(const ZasobyKucharz &ipc, StanPosilku &stan, const Komunikat &req)
{
    if (req.nadawca_pid <= 0)
        return;

    Komunikat odp;
    memset(&odp, 0, sizeof(odp));
    odp.mtype = MTYPE_KUCHARZ_ODP_BASE + static_cast<long>(req.nadawca_pid);
    odp.nadawca_pid = getpid();
    odp.cel_id = stan.nr_posilku;

    bool dieta_alt = (req.typ_zdarzenia == KUCHARZ_PROSBA_ALT);
    int &pula = dieta_alt ? stan.porcje_alt : stan.porcje_std;
    int &wydane = dieta_alt ? stan.wydane_alt : stan.wydane_std;

    if (!stan.aktywny)
    {
        odp.typ_zdarzenia = KUCHARZ_ODP_ZAMKNIETY;
    }
    else if (pula <= 0)
    {
        odp.typ_zdarzenia = KUCHARZ_ODP_BRAK;
        loguj(ipc.sem_id, ipc.shm, "KUCHARZ", "Brak porcji %s (%s) dla PID=%d",
              nazwa_posilku(stan.nr_posilku), dieta_alt ? "alt" : "std",
              static_cast<int>(req.nadawca_pid));
    }
    else
    {
        pula--;
        wydane++;
        odp.typ_zdarzenia = KUCHARZ_ODP_WYDANO;
        const char *tryb = (req.cel_id == CEL_IZOLATKA) ? "dostawa izolatka"
                           : (req.cel_id == 3)          ? "dostawa cela"
                                                        : "stolowka";
        loguj(ipc.sem_id, ipc.shm, "KUCHARZ", "Wydano %s (%s, %s) dla PID=%d",
              nazwa_posilku(stan.nr_posilku), dieta_alt ? "alt" : "std",
              tryb, static_cast<int>(req.nadawca_pid));
    }
    wyslij_odpowiedz(ipc.msg_kucharz_id, odp);
}

int main()
{
    rejestruj_sygnaly();
    ZasobyKucharz ipc = podlacz_ipc();
    StanPosilku stan;
    loguj(ipc.sem_id, ipc.shm, "KUCHARZ", "Start procesu kucharza");

    while (!g_koniec)
    {
        Komunikat msg;
        memset(&msg, 0, sizeof(msg));
        // -MTYPE_KUCHARZ_PROSBA daje priorytet sterowaniu (1) nad prosbami (2)
        if (msgrcv(ipc.msg_kucharz_id, &msg, ROZMIAR_KOMUNIKATU, -MTYPE_KUCHARZ_PROSBA, 0) == -1)
        {
            if (errno == EINTR)
                continue;
            if (errno == EIDRM || errno == EINVAL)
                break;
            perror("msgrcv kucharz");
            break;
        }
        if (msg.mtype == MTYPE_KUCHARZ_STER && msg.typ_zdarzenia == KUCHARZ_START_POSILKU)
            rozpocznij_posilek(ipc, stan, msg.cel_id);
        else if (msg.mtype == MTYPE_KUCHARZ_STER && msg.typ_zdarzenia == KUCHARZ_KONIEC_POSILKU)
            wyczysc_posilek(ipc, stan);
        else if (msg.mtype == MTYPE_KUCHARZ_STER && msg.typ_zdarzenia == KUCHARZ_ZAMKNIJ)
            break;
        else if (msg.mtype == MTYPE_KUCHARZ_PROSBA)
            obsluz_prosbe(ipc, stan, msg);
    }

    if (stan.aktywny)
        wyczysc_posilek(ipc, stan);
    loguj(ipc.sem_id, ipc.shm, "KUCHARZ", "Koniec pracy kucharza");
    odlacz_ipc(ipc);
    return 0;
}