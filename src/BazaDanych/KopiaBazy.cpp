#include "KopiaBazy.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace {

constexpr const char* kNaglowek = "MAGMASS-KOPIA 1";

/// FNV-1a 64 bity liczone przyrostowo
struct Suma {
    std::uint64_t h = 1469598103934665603ULL;
    void dodaj(const char* d, size_t n) {
        for (size_t i = 0; i < n; ++i) { h ^= static_cast<unsigned char>(d[i]); h *= 1099511628211ULL; }
    }
    void dodaj(const std::string& s) { dodaj(s.data(), s.size()); }
    std::string hex() const { char b[20]; std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(h)); return b; }
};

std::string cytuj(PGconn* c, const std::string& nazwa) {
    char* q = PQescapeIdentifier(c, nazwa.c_str(), nazwa.size());
    std::string w = q ? q : "\"" + nazwa + "\"";
    if (q) PQfreemem(q);
    return w;
}

std::string bladPg(PGconn* c) {
    std::string b = PQerrorMessage(c) ? PQerrorMessage(c) : "";
    while (!b.empty() && (b.back() == '\n' || b.back() == '\r')) b.pop_back();
    return b;
}

bool polecenie(PGconn* c, const std::string& sql, std::string& blad) {
    PGresult* r = PQexec(c, sql.c_str());
    const bool ok = r && (PQresultStatus(r) == PGRES_COMMAND_OK || PQresultStatus(r) == PGRES_TUPLES_OK);
    if (!ok) blad = bladPg(c);
    if (r) PQclear(r);
    return ok;
}

std::vector<std::string> podziel(const std::string& s, char z) {
    std::vector<std::string> w;
    size_t p = 0;
    while (true) {
        const size_t k = s.find(z, p);
        if (k == std::string::npos) { w.push_back(s.substr(p)); break; }
        w.push_back(s.substr(p, k - p));
        p = k + 1;
    }
    return w;
}

std::string polacz(const std::vector<std::string>& v, char z) {
    std::string w;
    for (size_t i = 0; i < v.size(); ++i) { if (i) w += z; w += v[i]; }
    return w;
}

/// Tabele programu (tbl_*) w schemacie public
bool tabeleBazy(PolaczenieBazy& p, std::vector<std::string>& wynik, std::string& blad) {
    auto r = p.zapytanie("SELECT tablename FROM pg_tables WHERE schemaname = 'public' AND tablename LIKE 'tbl\\_%' ORDER BY 1");
    if (!r) { blad = p.pobierzBlad(); return false; }
    for (int i = 0; i < r->liczbaWierszy(); ++i) wynik.push_back(r->tekst(i, 0));
    return true;
}

/// Kolumny tabeli, do których wolno wpisywać (bez kolumn generowanych), w kolejności tabeli
std::vector<std::string> kolumnyTabeli(PolaczenieBazy& p, const std::string& tabela) {
    std::vector<std::string> w;
    auto r = p.zapytanie("SELECT column_name FROM information_schema.columns WHERE table_schema = 'public' AND table_name = $1 "
                         "AND is_generated = 'NEVER' ORDER BY ordinal_position", {tabela});
    if (r) for (int i = 0; i < r->liczbaWierszy(); ++i) w.push_back(r->tekst(i, 0));
    return w;
}

/// Kolejność ładowania: tabele nadrzędne (klucze obce) przed podrzędnymi
std::vector<std::string> kolejnoscFK(PolaczenieBazy& p, const std::vector<std::string>& tabele) {
    std::map<std::string, std::set<std::string>> rodzice;   // tabela -> tabele, od których zależy
    for (const auto& t : tabele) rodzice[t];
    auto r = p.zapytanie("SELECT (SELECT relname FROM pg_class WHERE oid = conrelid), (SELECT relname FROM pg_class WHERE oid = confrelid) "
                         "FROM pg_constraint WHERE contype = 'f' AND connamespace = 'public'::regnamespace");
    if (r) {
        for (int i = 0; i < r->liczbaWierszy(); ++i) {
            const std::string a = r->tekst(i, 0), b = r->tekst(i, 1);
            if (a != b && rodzice.count(a) && rodzice.count(b)) rodzice[a].insert(b);
        }
    }
    std::vector<std::string> wynik;
    std::set<std::string> gotowe;
    while (wynik.size() < tabele.size()) {
        bool postep = false;
        for (const auto& t : tabele) {
            if (gotowe.count(t)) continue;
            bool wolna = true;
            for (const auto& rodzic : rodzice[t]) if (!gotowe.count(rodzic)) { wolna = false; break; }
            if (wolna) { wynik.push_back(t); gotowe.insert(t); postep = true; }
        }
        if (!postep) {   // cykl: dołóż resztę w kolejności alfabetycznej
            for (const auto& t : tabele) if (!gotowe.count(t)) { wynik.push_back(t); gotowe.insert(t); }
        }
    }
    return wynik;
}

bool wczytajPlik(const std::string& sciezka, std::string& zawartosc, std::string& blad) {
    std::ifstream f(fs::u8path(sciezka), std::ios::binary);
    if (!f) { blad = "Nie można otworzyć pliku kopii."; return false; }
    std::ostringstream ss;
    ss << f.rdbuf();
    zawartosc = ss.str();
    return true;
}

struct BlokTabeli {
    std::string tabela;
    std::vector<std::string> kolumny;
    long long wiersze = 0;
    size_t poczatek = 0, bajty = 0;   // położenie danych w pliku
};

struct Kopia {
    NaglowekKopii naglowek;
    std::vector<BlokTabeli> bloki;
    std::vector<std::pair<std::string, std::string>> sekwencje;
};

/// Wczytuje i sprawdza strukturę pliku oraz sumę kontrolną
bool rozbierz(const std::string& d, Kopia& k, std::string& blad) {
    size_t poz = 0;
    auto wiersz = [&](std::string& w) {
        const size_t e = d.find('\n', poz);
        if (e == std::string::npos) return false;
        w = d.substr(poz, e - poz);
        poz = e + 1;
        return true;
    };
    std::string w;
    if (!wiersz(w) || w != kNaglowek) { blad = "To nie jest plik kopii Magmass albo ma nieznany format."; return false; }
    k.naglowek.format = 1;
    while (wiersz(w) && !w.empty()) {
        const auto p = podziel(w, '\t');
        if (p.size() < 2) continue;
        if (p[0] == "program") k.naglowek.program = p[1];
        else if (p[0] == "baza") k.naglowek.baza = p[1];
        else if (p[0] == "data") k.naglowek.data = p[1];
        else if (p[0] == "schemat") k.naglowek.schemat = std::atoi(p[1].c_str());
        else if (p[0] == "tabele") k.naglowek.tabele = std::atoi(p[1].c_str());
    }
    if (k.naglowek.schemat <= 0) { blad = "Plik kopii ma uszkodzony nagłówek."; return false; }
    while (true) {
        const size_t przed = poz;
        if (!wiersz(w)) { blad = "Plik kopii jest ucięty (brak sumy kontrolnej)."; return false; }
        const auto p = podziel(w, '\t');
        if (p[0] == "T" && p.size() == 5) {
            BlokTabeli b;
            b.tabela = p[1];
            if (!p[2].empty()) b.kolumny = podziel(p[2], ',');
            b.wiersze = std::atoll(p[3].c_str());
            b.bajty = static_cast<size_t>(std::atoll(p[4].c_str()));
            b.poczatek = poz;
            if (poz + b.bajty + 1 > d.size() || d[poz + b.bajty] != '\n') { blad = "Plik kopii jest uszkodzony (tabela " + b.tabela + ")."; return false; }
            poz += b.bajty + 1;
            k.bloki.push_back(std::move(b));
        } else if (p[0] == "S" && p.size() == 3) {
            k.sekwencje.emplace_back(p[1], p[2]);
        } else if (p[0] == "K" && p.size() == 2) {
            Suma s;
            s.dodaj(d.data(), przed);
            if (s.hex() != p[1]) { blad = "Suma kontrolna się nie zgadza: plik jest uszkodzony."; return false; }
            break;
        } else {
            blad = "Plik kopii jest uszkodzony.";
            return false;
        }
    }
    if (static_cast<int>(k.bloki.size()) != k.naglowek.tabele) { blad = "Plik kopii jest niekompletny."; return false; }
    return true;
}

}  // namespace

namespace KopiaBazy {

std::string proponowanaNazwa(const std::string& baza, std::time_t czas) {
    char b[40];
    std::tm t{};
#ifdef _WIN32
    localtime_s(&t, &czas);
#else
    localtime_r(&czas, &t);
#endif
    std::strftime(b, sizeof b, "%Y-%m-%d_%H%M", &t);
    std::string nazwa;
    for (char ch : baza) nazwa += (std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '-') ? ch : '_';
    return "Magmass-kopia-" + nazwa + "-" + b + ".mmkopia";
}

bool sprawdz(const std::string& sciezka, NaglowekKopii& naglowek, std::string& blad) {
    std::string d;
    if (!wczytajPlik(sciezka, d, blad)) return false;
    Kopia k;
    if (!rozbierz(d, k, blad)) return false;
    naglowek = k.naglowek;
    return true;
}

WynikKopii utworz(PolaczenieBazy& p, const std::string& sciezka, const std::string& wersjaProgramu, int wersjaSchematu,
                  const PostepKopii& postep) {
    WynikKopii wynik;
    PGconn* c = p.uchwyt();
    if (!p.czyPolaczony() || !c) { wynik.blad = "Brak połączenia z bazą."; return wynik; }
    std::vector<std::string> tabele;
    if (!tabeleBazy(p, tabele, wynik.blad)) return wynik;
    if (tabele.empty()) { wynik.blad = "W bazie nie ma tabel programu. Najpierw utwórz strukturę (Baza danych → Utwórz / zaktualizuj strukturę)."; return wynik; }

    const fs::path docelowa = fs::u8path(sciezka);
    const fs::path tymczasowa = fs::u8path(sciezka + ".tmp");
    std::ofstream out(tymczasowa, std::ios::binary | std::ios::trunc);
    if (!out) { wynik.blad = "Nie można zapisać pliku kopii w tym miejscu."; return wynik; }

    Suma suma;
    auto zapisz = [&](const char* d, size_t n) { out.write(d, static_cast<std::streamsize>(n)); suma.dodaj(d, n); };
    auto zapiszT = [&](const std::string& s) { zapisz(s.data(), s.size()); };
    auto porzuc = [&](const std::string& blad) {
        out.close();
        std::error_code ec;
        fs::remove(tymczasowa, ec);
        PQclear(PQexec(c, "ROLLBACK"));
        wynik.ok = false;
        wynik.blad = blad;
        return wynik;
    };

    std::string blad;
    if (!polecenie(c, "BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY", blad)) return porzuc(blad);

    char data[40];
    const std::time_t teraz = std::time(nullptr);
    std::tm t{};
#ifdef _WIN32
    localtime_s(&t, &teraz);
#else
    localtime_r(&teraz, &t);
#endif
    std::strftime(data, sizeof data, "%Y-%m-%d %H:%M:%S", &t);
    zapiszT(std::string(kNaglowek) + "\nprogram\t" + wersjaProgramu + "\nbaza\t" + p.nazwaBazy() + "\ndata\t" + data +
            "\nschemat\t" + std::to_string(wersjaSchematu) + "\ntabele\t" + std::to_string(tabele.size()) + "\n\n");

    int nr = 0;
    for (const auto& tabela : tabele) {
        if (postep) postep(tabela, ++nr, static_cast<int>(tabele.size()));
        const auto kolumny = kolumnyTabeli(p, tabela);
        if (kolumny.empty()) return porzuc("Tabela " + tabela + " nie ma kolumn.");
        std::string lista;
        for (size_t i = 0; i < kolumny.size(); ++i) { if (i) lista += ", "; lista += cytuj(c, kolumny[i]); }
        const std::string sql = "COPY public." + cytuj(c, tabela) + " (" + lista + ") TO STDOUT";
        PGresult* r = PQexec(c, sql.c_str());
        if (!r || PQresultStatus(r) != PGRES_COPY_OUT) { const std::string b = bladPg(c); if (r) PQclear(r); return porzuc("Odczyt tabeli " + tabela + ": " + b); }
        PQclear(r);
        std::string dane;
        while (true) {
            char* buf = nullptr;
            const int n = PQgetCopyData(c, &buf, 0);
            if (n > 0) { dane.append(buf, static_cast<size_t>(n)); PQfreemem(buf); }
            else if (n == -1) break;
            else { const std::string b = bladPg(c); return porzuc("Odczyt tabeli " + tabela + ": " + b); }
        }
        long long wiersze = 0;
        PGresult* koniec = PQgetResult(c);
        if (koniec) {
            if (PQresultStatus(koniec) != PGRES_COMMAND_OK) { const std::string b = bladPg(c); PQclear(koniec); return porzuc("Odczyt tabeli " + tabela + ": " + b); }
            wiersze = std::atoll(PQcmdTuples(koniec));
            PQclear(koniec);
        }
        while (PGresult* reszta = PQgetResult(c)) PQclear(reszta);
        zapiszT("T\t" + tabela + "\t" + polacz(kolumny, ',') + "\t" + std::to_string(wiersze) + "\t" + std::to_string(dane.size()) + "\n");
        zapisz(dane.data(), dane.size());
        zapiszT("\n");
        wynik.wiersze += wiersze;
        ++wynik.tabele;
    }

    auto sek = p.zapytanie("SELECT sequencename, last_value FROM pg_sequences WHERE schemaname = 'public' AND last_value IS NOT NULL ORDER BY 1");
    if (sek) for (int i = 0; i < sek->liczbaWierszy(); ++i) zapiszT("S\t" + sek->tekst(i, 0) + "\t" + sek->tekst(i, 1) + "\n");

    PQclear(PQexec(c, "ROLLBACK"));   // transakcja była tylko do odczytu
    const std::string k = "K\t" + suma.hex() + "\n";
    out.write(k.data(), static_cast<std::streamsize>(k.size()));
    out.flush();
    if (!out) { out.close(); std::error_code ec; fs::remove(tymczasowa, ec); wynik.blad = "Zapis pliku kopii się nie powiódł (brak miejsca na dysku?)."; return wynik; }
    out.close();
    std::error_code ec;
    fs::rename(tymczasowa, docelowa, ec);
    if (ec) { fs::remove(tymczasowa, ec); wynik.blad = "Nie można zapisać pliku kopii: " + ec.message(); return wynik; }
    wynik.bajty = static_cast<long long>(fs::file_size(docelowa, ec));
    wynik.ok = true;
    wynik.raport = "Zapisano " + std::to_string(wynik.tabele) + " tabel, " + std::to_string(wynik.wiersze) + " wierszy.";
    return wynik;
}

bool naprawNumeracje(PolaczenieBazy& p, std::string& blad) {
    static const char* const SQL =
        "DO $$ DECLARE r record; m bigint; l bigint; BEGIN "
        "FOR r IN SELECT format('%I.%I', n.nspname, c.relname) AS t, a.attname AS kol, "
        "                pg_get_serial_sequence(format('%I.%I', n.nspname, c.relname), a.attname) AS s "
        "         FROM pg_class c JOIN pg_namespace n ON n.oid = c.relnamespace "
        "         JOIN pg_attribute a ON a.attrelid = c.oid AND a.attnum > 0 AND NOT a.attisdropped "
        "         WHERE n.nspname = 'public' AND c.relkind = 'r' LOOP "
        "  IF r.s IS NOT NULL THEN "
        "    EXECUTE format('SELECT max(%I)::bigint FROM %s', r.kol, r.t) INTO m; "
        "    IF m IS NOT NULL THEN "
        "      EXECUTE format('SELECT last_value FROM %s', r.s) INTO l; "
        "      IF m >= l THEN PERFORM setval(r.s, m, true); END IF; "
        "    END IF; "
        "  END IF; "
        "END LOOP; END $$";
    if (!p.zapytanie(SQL)) { blad = p.pobierzBlad(); return false; }
    return true;
}

WynikKopii przywroc(PolaczenieBazy& p, const std::string& sciezka, int maksSchemat, const PostepKopii& postep) {
    WynikKopii wynik;
    PGconn* c = p.uchwyt();
    if (!p.czyPolaczony() || !c) { wynik.blad = "Brak połączenia z bazą."; return wynik; }
    std::string d;
    if (!wczytajPlik(sciezka, d, wynik.blad)) return wynik;
    Kopia k;
    if (!rozbierz(d, k, wynik.blad)) return wynik;
    if (k.naglowek.schemat > maksSchemat) {
        wynik.blad = "Kopia pochodzi z nowszej wersji programu (struktura " + std::to_string(k.naglowek.schemat) +
                     ", ten program obsługuje " + std::to_string(maksSchemat) + "). Zaktualizuj program.";
        return wynik;
    }
    std::vector<std::string> wBazie;
    if (!tabeleBazy(p, wBazie, wynik.blad)) return wynik;
    if (wBazie.empty()) { wynik.blad = "W bazie nie ma tabel programu. Najpierw utwórz strukturę (Baza danych → Utwórz / zaktualizuj strukturę)."; return wynik; }
    const std::set<std::string> zbiorBazy(wBazie.begin(), wBazie.end());

    // przed zmianami: czy kolumny z kopii istnieją w bazie
    std::map<std::string, const BlokTabeli*> wPliku;
    for (const auto& b : k.bloki) {
        if (!zbiorBazy.count(b.tabela)) { wynik.raport += "Pominięto tabelę " + b.tabela + " (nie ma jej w tej wersji programu).\n"; continue; }
        const auto kol = kolumnyTabeli(p, b.tabela);
        const std::set<std::string> zbKol(kol.begin(), kol.end());
        for (const auto& nazwa : b.kolumny)
            if (!zbKol.count(nazwa)) { wynik.blad = "Struktura tabeli " + b.tabela + " w bazie różni się od kopii (brak kolumny " + nazwa + "). Zaktualizuj strukturę bazy i spróbuj ponownie."; return wynik; }
        wPliku[b.tabela] = &b;
    }

    std::string blad;
    auto wycofaj = [&](const std::string& b) {
        PQclear(PQexec(c, "ROLLBACK"));
        wynik.ok = false;
        wynik.blad = b;
        return wynik;
    };
    if (!polecenie(c, "BEGIN", blad)) return wycofaj(blad);

    // wyzwalacze i klucze obce: superużytkownik wyłącza je ustawieniem sesji; właściciel tabel wyłącza wyzwalacze użytkownika
    bool superuzytkownik = false;
    if (auto r = p.zapytanie("SELECT rolsuper FROM pg_roles WHERE rolname = current_user")) superuzytkownik = r->liczbaWierszy() > 0 && r->logiczna(0, 0);
    bool wylaczoneWyzwalacze = false;
    if (superuzytkownik) {
        if (!polecenie(c, "SET LOCAL session_replication_role = replica", blad)) return wycofaj(blad);
    } else {
        std::string b2;
        bool wszystkie = true;
        for (const auto& t : wBazie) wszystkie = polecenie(c, "ALTER TABLE public." + cytuj(c, t) + " DISABLE TRIGGER USER", b2) && wszystkie;
        if (!wszystkie) return wycofaj("Konto bazy nie ma uprawnień właściciela tabel, więc nie można wczytać kopii: " + b2);
        wylaczoneWyzwalacze = true;
    }

    std::string lista;
    for (size_t i = 0; i < wBazie.size(); ++i) { if (i) lista += ", "; lista += "public." + cytuj(c, wBazie[i]); }
    if (!polecenie(c, "TRUNCATE " + lista + " RESTART IDENTITY CASCADE", blad)) return wycofaj("Czyszczenie tabel: " + blad);

    const auto kolejnosc = kolejnoscFK(p, wBazie);
    int nr = 0, razem = static_cast<int>(wPliku.size());
    for (const auto& tabela : kolejnosc) {
        const auto it = wPliku.find(tabela);
        if (it == wPliku.end()) continue;
        const BlokTabeli& b = *it->second;
        if (postep) postep(tabela, ++nr, razem);
        if (b.bajty == 0) { ++wynik.tabele; continue; }   // tabela była pusta
        std::string kol;
        for (size_t i = 0; i < b.kolumny.size(); ++i) { if (i) kol += ", "; kol += cytuj(c, b.kolumny[i]); }
        PGresult* r = PQexec(c, ("COPY public." + cytuj(c, tabela) + " (" + kol + ") FROM STDIN").c_str());
        if (!r || PQresultStatus(r) != PGRES_COPY_IN) { const std::string e = bladPg(c); if (r) PQclear(r); return wycofaj("Zapis tabeli " + tabela + ": " + e); }
        PQclear(r);
        constexpr size_t kPorcja = 1 << 16;
        for (size_t o = 0; o < b.bajty; o += kPorcja) {
            const size_t n = std::min(kPorcja, b.bajty - o);
            if (PQputCopyData(c, d.data() + b.poczatek + o, static_cast<int>(n)) != 1) { const std::string e = bladPg(c); PQputCopyEnd(c, "przerwano"); while (PGresult* x = PQgetResult(c)) PQclear(x); return wycofaj("Zapis tabeli " + tabela + ": " + e); }
        }
        if (PQputCopyEnd(c, nullptr) != 1) { const std::string e = bladPg(c); return wycofaj("Zapis tabeli " + tabela + ": " + e); }
        bool zle = false;
        std::string e;
        while (PGresult* x = PQgetResult(c)) {
            if (PQresultStatus(x) != PGRES_COMMAND_OK) { zle = true; if (e.empty()) e = bladPg(c); }
            PQclear(x);
        }
        if (zle) return wycofaj("Zapis tabeli " + tabela + ": " + e);
        auto liczba = p.zapytanie("SELECT count(*) FROM public." + cytuj(c, tabela));
        if (!liczba || liczba->liczba(0, 0) != b.wiersze) return wycofaj("Tabela " + tabela + ": liczba wczytanych wierszy nie zgadza się z kopią.");
        wynik.wiersze += b.wiersze;
        ++wynik.tabele;
    }

    for (const auto& s : k.sekwencje) {
        auto istnieje = p.zapytanie("SELECT 1 FROM pg_sequences WHERE schemaname = 'public' AND sequencename = $1", {s.first});
        if (!istnieje || istnieje->liczbaWierszy() == 0) continue;
        if (!p.zapytanie("SELECT setval(('public.' || quote_ident($1))::regclass, $2::bigint, true)", {s.first, s.second})) return wycofaj("Numeracja " + s.first + ": " + p.pobierzBlad());
    }
    // wartość pozycji (kopie ze starszej wersji jej nie mają, a wyzwalacze są na czas wczytywania wyłączone)
    if (!p.zapytanie("UPDATE public.tbl_elementy SET wartosc_pozycji = CASE WHEN cena_jednostkowa IS NULL THEN NULL "
                     "ELSE round(cena_jednostkowa * COALESCE(ilosc_dostepna, 0), 2) END "
                     "WHERE wartosc_pozycji IS DISTINCT FROM CASE WHEN cena_jednostkowa IS NULL THEN NULL "
                     "ELSE round(cena_jednostkowa * COALESCE(ilosc_dostepna, 0), 2) END"))
        return wycofaj("Wartość pozycji po wczytaniu: " + p.pobierzBlad());
    {
        std::string bladNum;
        if (!naprawNumeracje(p, bladNum)) return wycofaj("Numeracja po wczytaniu: " + bladNum);
    }
    if (wylaczoneWyzwalacze) {
        for (const auto& t : wBazie)
            if (!polecenie(c, "ALTER TABLE public." + cytuj(c, t) + " ENABLE TRIGGER USER", blad)) return wycofaj(blad);
    }
    if (!polecenie(c, "COMMIT", blad)) return wycofaj(blad);
    std::error_code ec;
    wynik.bajty = static_cast<long long>(fs::file_size(fs::u8path(sciezka), ec));
    wynik.ok = true;
    wynik.raport += "Przywrócono " + std::to_string(wynik.tabele) + " tabel, " + std::to_string(wynik.wiersze) + " wierszy (kopia z " + k.naglowek.data +
                    ", program " + k.naglowek.program + ").";
    return wynik;
}

}  // namespace KopiaBazy
