#include "common.h"

volatile sig_atomic_t g_koniec = 0;
volatile sig_atomic_t g_blokada_kantyny = 0;

struct ZasobyMagazyn
{
    int shm_id = -1;
    int sem_id = -1;
    int msg_magazyn_id = -1;
    PamiecDzielona *shm = nullptr;
};

// Handler sygnalow POSIX - ustawia wylacznie flagi (async-signal-safe)
void obsluz_sygnal(int sig)
{
    if (sig == SIGTERM)
        g_koniec = 1;
    else if (sig == SIGUSR2)
        g_blokada_kantyny = 1;
}

// Bez SA_RESTART, zeby sygnal przerwal blokujace msgrcv z EINTR
void rejestruj_sygnaly()
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluz_sygnal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sprawdz_blad(sigaction(SIGTERM, &sa, nullptr), "sigaction SIGTERM magazyn");
    sprawdz_blad(sigaction(SIGUSR2, &sa, nullptr), "sigaction SIGUSR2 magazyn");
}

// Zasoby usuwa tylko Dyrektor, tu wystarczy odpiac SHM
void odlacz_ipc(ZasobyMagazyn &ipc)
{
    if (ipc.shm != nullptr && ipc.shm != reinterpret_cast<PamiecDzielona *>(-1))
    {
        if (shmdt(ipc.shm) == -1)
            perror("Blad shmdt magazyn");
        ipc.shm = nullptr;
    }
}

// Podpina sie do istniejacych zasobow IPC utworzonych przez Dyrektora (bez IPC_CREAT)
ZasobyMagazyn podlacz_ipc()
{
    ZasobyMagazyn ipc;
    ipc.shm_id = shmget(generuj_klucz(FTOK_SHM), sizeof(PamiecDzielona), 0600);
    sprawdz_blad(ipc.shm_id, "shmget magazyn");
    void *wsk = shmat(ipc.shm_id, nullptr, 0);
    if (wsk == reinterpret_cast<void *>(-1))
        sprawdz_blad(-1, "shmat magazyn");
    ipc.shm = static_cast<PamiecDzielona *>(wsk);
    ipc.sem_id = semget(generuj_klucz(FTOK_SEM), LICZBA_SEMAFOROW, 0600);
    if (ipc.sem_id == -1)
    {
        perror("semget magazyn");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    ipc.msg_magazyn_id = msgget(generuj_klucz(FTOK_MSG_MAGAZYN), 0600);
    if (ipc.msg_magazyn_id == -1)
    {
        perror("msgget magazyn");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    return ipc;
}

struct Depozyt
{
    bool zajety;
    pid_t pid;
    char rzeczy[128];
    char skonfiskowane[128];
};

// IPC_NOWAIT chroni magazyn przed zawieszeniem, gdy klient zniknie przed odczytem
void wyslij_odpowiedz(int msg_id, const Komunikat &odp)
{
    while (msgsnd(msg_id, &odp, ROZMIAR_KOMUNIKATU, IPC_NOWAIT) == -1)
    {
        if (errno == EINTR)
            continue;
        if (errno != EIDRM && errno != EINVAL)
            perror("msgsnd odpowiedz magazyn");
        break;
    }
}

// Szuka indeksu zajetego slotu depozytu dla podanego PID-u (-1 gdy brak)
int znajdz_slot(const Depozyt depozyty[], pid_t pid)
{
    for (int i = 0; i < MAX_WIEZNIOW; i++)
        if (depozyty[i].zajety && depozyty[i].pid == pid)
            return i;
    return -1;
}

// Reuzywa slot, jesli Kontrola zdazyla juz przekazac konfiskate dla tego PID-u
int znajdz_lub_utworz_slot(Depozyt depozyty[], pid_t pid)
{
    int idx = znajdz_slot(depozyty, pid);
    if (idx != -1)
        return idx;

    for (int i = 0; i < MAX_WIEZNIOW; i++)
    {
        if (!depozyty[i].zajety)
        {
            memset(&depozyty[i], 0, sizeof(Depozyt));
            depozyty[i].zajety = true;
            depozyty[i].pid = pid;
            return i;
        }
    }
    return -1;
}

// Przyjmuje depozyt nowego wieznia i odsyla potwierdzenie wydania wyposazenia
void obsluz_depozyt(const ZasobyMagazyn &ipc, Depozyt depozyty[], const Komunikat &req)
{
    if (req.nadawca_pid <= 0)
        return;

    Komunikat odp;
    memset(&odp, 0, sizeof(odp));
    odp.mtype = MTYPE_MAGAZYN_ODP_BASE + static_cast<long>(req.nadawca_pid);
    odp.nadawca_pid = getpid();

    int idx = znajdz_lub_utworz_slot(depozyty, req.nadawca_pid);
    if (idx == -1)
    {
        odp.typ_zdarzenia = MAGAZYN_ODP_BRAK;
        loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Brak miejsca na depozyt dla PID=%d",
              static_cast<int>(req.nadawca_pid));
    }
    else
    {
        snprintf(depozyty[idx].rzeczy, sizeof(depozyty[idx].rzeczy), "%s", req.opis);
        odp.typ_zdarzenia = MAGAZYN_ODP_OK;
        snprintf(odp.opis, sizeof(odp.opis), "Wydano odziez i wyposazenie");
        loguj(ipc.sem_id, ipc.shm, "MAGAZYN",
              "Przyjeto depozyt od PID=%d (%s), wydano wyposazenie",
              static_cast<int>(req.nadawca_pid),
              depozyty[idx].rzeczy[0] ? depozyty[idx].rzeczy : "brak");
    }
    wyslij_odpowiedz(ipc.msg_magazyn_id, odp);
}

// Zapisuje przedmiot skonfiskowany przez Kontrole (bez odpowiedzi zwrotnej do kolejki)
void obsluz_konfiskate(const ZasobyMagazyn &ipc, Depozyt depozyty[], const Komunikat &req)
{
    if (req.cel_id <= 0)
        return;

    int idx = znajdz_lub_utworz_slot(depozyty, static_cast<pid_t>(req.cel_id));
    if (idx == -1)
    {
        loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Brak miejsca na konfiskate dla PID=%d", req.cel_id);
        return;
    }

    const char *przedmiot = req.opis[0] ? req.opis : "nieznany";
    char *cel = depozyty[idx].skonfiskowane;
    size_t zajete = strlen(cel);
    size_t max_len = sizeof(depozyty[idx].skonfiskowane);
    // 3 bajty rezerwy na separator ", " i '\0'
    if (zajete == 0)
        snprintf(cel, max_len, "%s", przedmiot);
    else if (zajete + 3 < max_len)
        snprintf(cel + zajete, max_len - zajete, ", %.*s",
                 static_cast<int>(max_len - zajete - 3), przedmiot);

    loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Przyjeto konfiskate dla PID=%d: %s",
          req.cel_id, przedmiot);
}

// Oddaje depozyt wiezniowi przy wyjsciu z zakladu i zwalnia jego slot w tablicy
void obsluz_zwrot(const ZasobyMagazyn &ipc, Depozyt depozyty[], const Komunikat &req)
{
    if (req.nadawca_pid <= 0)
        return;

    Komunikat odp;
    memset(&odp, 0, sizeof(odp));
    odp.mtype = MTYPE_MAGAZYN_ODP_BASE + static_cast<long>(req.nadawca_pid);
    odp.nadawca_pid = getpid();

    int idx = znajdz_slot(depozyty, req.nadawca_pid);
    if (idx == -1)
    {
        odp.typ_zdarzenia = MAGAZYN_ODP_BRAK;
        loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Brak depozytu do zwrotu dla PID=%d",
              static_cast<int>(req.nadawca_pid));
    }
    else
    {
        odp.typ_zdarzenia = MAGAZYN_ODP_OK;
        snprintf(odp.opis, sizeof(odp.opis), "%s", depozyty[idx].rzeczy);
        loguj(ipc.sem_id, ipc.shm, "MAGAZYN",
              "Zwrocono depozyt PID=%d (rzeczy: %s, konfiskata: %s)",
              static_cast<int>(req.nadawca_pid),
              depozyty[idx].rzeczy[0] ? depozyty[idx].rzeczy : "brak",
              depozyty[idx].skonfiskowane[0] ? depozyty[idx].skonfiskowane : "brak");
        memset(&depozyty[idx], 0, sizeof(Depozyt));
    }
    wyslij_odpowiedz(ipc.msg_magazyn_id, odp);
}

// Realizuje zakup w kantynie po sprawdzeniu blokady SIGUSR2, izolatki i zakazu indywidualnego
void obsluz_zakupy(const ZasobyMagazyn &ipc, bool blokada_lokalna, const Komunikat &req)
{
    if (req.nadawca_pid <= 0)
        return;

    Komunikat odp;
    memset(&odp, 0, sizeof(odp));
    odp.mtype = MTYPE_MAGAZYN_ODP_BASE + static_cast<long>(req.nadawca_pid);
    odp.nadawca_pid = getpid();

    bool blokada_shm = false, znaleziony = false, zakaz_ind = false, w_izolatce = false;

    while (!semafor_op(ipc.sem_id, SEM_SHM, -1))
        if (g_koniec)
            return;

    blokada_shm = ipc.shm->blokada_kantyny;
    for (int i = 0; i < MAX_WIEZNIOW; i++)
    {
        if (ipc.shm->wiezniowie[i].aktywny && ipc.shm->wiezniowie[i].pid == req.nadawca_pid)
        {
            znaleziony = true;
            zakaz_ind = ipc.shm->wiezniowie[i].zakaz_kantyny;
            w_izolatce = ipc.shm->wiezniowie[i].w_izolatce;
            break;
        }
    }
    // Zwolnienie muteksu przed logowaniem, zeby nie trzymac dwoch semaforow naraz
    while (!semafor_op(ipc.sem_id, SEM_SHM, 1))
    {
    }

    if (blokada_lokalna || blokada_shm || g_blokada_kantyny)
    {
        odp.typ_zdarzenia = MAGAZYN_ODP_BLOKADA;
        loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Odmowa zakupow PID=%d: blokada kantyny (SIGUSR2)",
              static_cast<int>(req.nadawca_pid));
    }
    else if (!znaleziony)
    {
        odp.typ_zdarzenia = MAGAZYN_ODP_BRAK;
        loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Odmowa zakupow PID=%d: brak w rejestrze",
              static_cast<int>(req.nadawca_pid));
    }
    else if (zakaz_ind || w_izolatce)
    {
        odp.typ_zdarzenia = MAGAZYN_ODP_ZAKAZ_IND;
        loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Odmowa zakupow PID=%d: %s",
              static_cast<int>(req.nadawca_pid),
              w_izolatce ? "pobyt w izolatce" : "indywidualny zakaz");
    }
    else
    {
        odp.typ_zdarzenia = MAGAZYN_ODP_OK;
        snprintf(odp.opis, sizeof(odp.opis), "Zakupiono: %.110s", req.opis);
        loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Zakup w kantynie PID=%d (%s)",
              static_cast<int>(req.nadawca_pid), req.opis[0] ? req.opis : "standard");
    }
    wyslij_odpowiedz(ipc.msg_magazyn_id, odp);
}

// Glowna petla Magazynu: obsluga SIGUSR2 oraz blokujacy odbior zgloszen z kolejki IPC
int main()
{
    rejestruj_sygnaly();
    ZasobyMagazyn ipc = podlacz_ipc();
    static Depozyt depozyty[MAX_WIEZNIOW]; // w BSS zamiast na stosie (~60 KB)
    bool blokada_kantyny = false;

    loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Start procesu magazynu");

    while (!g_koniec)
    {
        if (g_blokada_kantyny)
        {
            g_blokada_kantyny = 0;
            if (!blokada_kantyny)
            {
                blokada_kantyny = true;
                loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "SIGUSR2: zablokowano zakupy w kantynie");
            }
        }

        Komunikat msg;
        memset(&msg, 0, sizeof(msg));
        // Ujemny msgtyp daje priorytet sterowaniu (1) nad zgloszeniami (2)
        if (msgrcv(ipc.msg_magazyn_id, &msg, ROZMIAR_KOMUNIKATU, -MTYPE_MAGAZYN_PROSBA, 0) == -1)
        {
            if (errno == EINTR)
                continue;
            if (errno == EIDRM || errno == EINVAL)
                break;
            perror("msgrcv magazyn");
            break;
        }
        msg.opis[sizeof(msg.opis) - 1] = '\0';

        if (msg.mtype == MTYPE_MAGAZYN_STER && msg.typ_zdarzenia == MAGAZYN_ZAMKNIJ)
            break;
        if (msg.mtype != MTYPE_MAGAZYN_PROSBA)
            continue;

        if (msg.typ_zdarzenia == MAGAZYN_DEPOZYT)
            obsluz_depozyt(ipc, depozyty, msg);
        else if (msg.typ_zdarzenia == MAGAZYN_KONFISKATA)
            obsluz_konfiskate(ipc, depozyty, msg);
        else if (msg.typ_zdarzenia == MAGAZYN_ZAKUPY)
            obsluz_zakupy(ipc, blokada_kantyny, msg);
        else if (msg.typ_zdarzenia == MAGAZYN_ZWROT)
            obsluz_zwrot(ipc, depozyty, msg);
    }

    loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Koniec pracy magazynu");
    odlacz_ipc(ipc);
    return 0;
}