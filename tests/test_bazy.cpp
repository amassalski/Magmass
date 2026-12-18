// Testy warstwy bazy danych i konfiguracji (bez wxWidgets).
//
// Wymagają działającego PostgreSQL. Parametry z zmiennych środowiskowych:
//   DM_TEST_HOST (localhost), DM_TEST_PORT (5432), DM_TEST_DB (dm_test),
//   DM_TEST_USER (postgres), DM_TEST_PASSWORD (puste), DM_TEST_SQL (../sql)
// Uwaga: test wykonuje skrypty SQL na wskazanej bazie i tworzy w niej dane
// testowe (sprząta po sobie). Używaj osobnej bazy testowej.

#include "BazaDanych/KopiaBazy.h"
#include "BazaDanych/ManagerBazyDanych.h"
#include "Eksport/EksportCSV.h"
#include "Import/ImportKategorii.h"
#include "Logika/DopasowanieBOM.h"
#include "Logika/LogikaMagazynu.h"
#include "Logika/LogikaProjektow.h"
#include "Logika/LogikaRaportow.h"
#include "Logika/LogikaSklepow.h"
#include "Eksport/EksportRaport.h"
#include "Narzedzia/Liczby.h"
#include "Narzedzia/Miejsce.h"
#include "Logika/ImportCSVElementow.h"
#include "Logika/ImportElementow.h"
#include "Logika/LogikaKatalogu.h"
#include "Logika/LogikaSlownikaParametrow.h"
#include "Logika/OpisyParametrow.h"
#include "Logika/LogikaObudow.h"
#include "Logika/LogikaKsiazek.h"
#include "Logika/KsiazkiCSV.h"
#include "Logika/LogikaNarzedzi.h"
#include "Logika/LogikaSerwisu.h"
#include "Logika/NarzedziaCSV.h"
#include "Import/MetadaneKsiazek.h"
#include "Logika/SzeregiE.h"
#include "Pomoc/PomocKontekstowa.h"
#include "Narzedzia/Konfiguracja.h"

#include <algorithm>
#include <clocale>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

namespace fs = std::filesystem;

static int bledy = 0;
static int sprawdzenia = 0;

#define CHECK(warunek)                                                                  \
    do {                                                                                \
        ++sprawdzenia;                                                                  \
        if (!(warunek)) {                                                               \
            ++bledy;                                                                    \
            std::cerr << "BŁĄD " << __FILE__ << ":" << __LINE__ << "  " #warunek "\n"; \
        }                                                                               \
    } while (0)

static std::string env(const char* nazwa, const char* domyslna) {
    const char* v = std::getenv(nazwa);
    return v ? v : domyslna;
}

static void zapisz(const fs::path& p, const std::string& tresc) {
    std::ofstream(p, std::ios::binary) << tresc;
}

static std::string wczytaj(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static void testKonfiguracji(const fs::path& tmp) {
    std::cout << "[konfiguracja]\n";
    Konfiguracja& k = Konfiguracja::pobierz();
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();

    // 1. Stary, płaski plik z BOM i CRLF oraz nieznaną sekcją
    const fs::path plik = tmp / "config.ini";
    zapisz(plik, "\xEF\xBB\xBF# stary\r\nhost=192.168.111.100\r\nport=5433\r\nbaza=elektronika\r\n"
                 "uzytkownik=postgres\r\nhaslo=\r\n\r\n[moduly]\r\nkamera=1\r\n");
    m.ustawSciezkeKonfiguracji(plik.u8string());
    CHECK(m.wczytajUstawienia());
    CHECK(m.pobierzUstawienia().host == "192.168.111.100");
    CHECK(m.pobierzUstawienia().port == 5433);
    CHECK(m.pobierzUstawienia().bazaDanych == "elektronika");
    CHECK(m.pobierzUstawienia().haslo.empty());

    // 2. Zapis zmienia format na sekcyjny, zachowuje nieznane sekcje
    UstawieniaBazy us = m.pobierzUstawienia();
    us.haslo = "tajne łąka'\"";
    m.ustawUstawienia(us);
    CHECK(m.zapiszUstawienia());
    const std::string po = wczytaj(plik);
    CHECK(po.find("[baza]") != std::string::npos);
    CHECK(po.find("[moduly]") != std::string::npos);
    CHECK(po.find("kamera=1") != std::string::npos);
    CHECK(po.find("\nhost=192.168.111.100\n\n") == std::string::npos); // brak starych płaskich kluczy
    CHECK(m.wczytajUstawienia());
    CHECK(m.pobierzUstawienia().haslo == "tajne łąka'\"");
    CHECK(!fs::exists(tmp / "config.ini.tmp"));

    // 3. Bez zapamiętywania hasła plik go nie zawiera
    us.zapamietajHaslo = false;
    m.ustawUstawienia(us);
    CHECK(m.zapiszUstawienia());
    CHECK(wczytaj(plik).find("tajne") == std::string::npos);
    CHECK(wczytaj(plik).find("\nhaslo=") == std::string::npos);

    // 4. Uszkodzone wartości nie przewracają programu
    zapisz(plik, "[baza]\nport=abc\nhost=serwer\n");
    CHECK(m.wczytajUstawienia());
    CHECK(m.pobierzUstawienia().port == 5432);
    CHECK(m.pobierzUstawienia().host == "serwer");
    zapisz(plik, "[baza]\nport=99999\n");
    CHECK(m.wczytajUstawienia());
    CHECK(m.pobierzUstawienia().port == 5432);

    // 5. Brak pliku = domyślne ustawienia
    m.ustawSciezkeKonfiguracji((tmp / "nie_ma.ini").u8string());
    CHECK(m.wczytajUstawienia());
    CHECK(m.pobierzUstawienia().host == "localhost");

    // 6. Ustawienia aplikacji (ścieżki z polskimi znakami, progi kolorów)
    m.ustawSciezkeKonfiguracji((tmp / "app.ini").u8string());
    UstawieniaBazowe ub;
    ub.sciezkaObrazki = "C:/Użytkownik/Zdjęcia";
    ub.prefixEAN = 29;
    ub.rozmiarFontu = 14;
    ub.kursywa = true;
    ub.koloryProgow[5] = "#FFAA00";
    ub.koloryProgow[0] = "#FF0000";
    k.ustawUstawieniaAplikacji(ub);
    CHECK(k.zapisz());
    CHECK(k.wczytaj());
    const UstawieniaBazowe w = k.pobierzUstawieniaAplikacji();
    CHECK(w.sciezkaObrazki == "C:/Użytkownik/Zdjęcia");
    CHECK(w.prefixEAN == 29 && w.rozmiarFontu == 14 && w.kursywa && !w.pogrubienie);
    CHECK(w.koloryProgow.size() == 2 && w.koloryProgow.at(5) == "#FFAA00");

    // 7. Ścieżka z polskimi znakami (UTF-8)
    const fs::path katalogPl = tmp / u8"zażółć_gęślą";
    m.ustawSciezkeKonfiguracji((katalogPl / "config.ini").u8string());
    CHECK(m.zapiszUstawienia());
    CHECK(fs::exists(katalogPl / "config.ini"));

    CHECK(Konfiguracja::znajdzPierwszyIstniejacy({"/nie/ma", plik.u8string()}) == plik.u8string());
    CHECK(Konfiguracja::znajdzPierwszyIstniejacy({"/nie/ma"}).empty());
}

static void testBazy(const fs::path& tmp) {
    std::cout << "[baza danych]\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();

    UstawieniaBazy us;
    us.host = env("DM_TEST_HOST", "localhost");
    us.port = std::atoi(env("DM_TEST_PORT", "5432").c_str());
    us.bazaDanych = env("DM_TEST_DB", "dm_test");
    us.uzytkownik = env("DM_TEST_USER", "postgres");
    us.haslo = env("DM_TEST_PASSWORD", "");
    us.timeoutSek = 3;

    // Złe hasło / zła baza / zły port dają czytelny błąd i nie wieszają programu
    {
        UstawieniaBazy zle = us;
        zle.haslo = "zle haslo";
        std::string blad;
        CHECK(!ManagerBazyDanych::testujUstawienia(zle, blad));
        CHECK(!blad.empty());
        zle = us;
        zle.bazaDanych = "nie_ma_takiej_bazy";
        CHECK(!ManagerBazyDanych::testujUstawienia(zle, blad));
        CHECK(!blad.empty());
        zle = us;
        zle.port = 1;
        CHECK(!ManagerBazyDanych::testujUstawienia(zle, blad));
        CHECK(!blad.empty());
    }

    std::string blad, wersja;
    CHECK(ManagerBazyDanych::testujUstawienia(us, blad, &wersja));
    CHECK(!wersja.empty());
    CHECK(!m.czyPolaczony()); // test na osobnym połączeniu nie łączy singletona

    m.ustawUstawienia(us);
    CHECK(m.polacz());
    CHECK(m.czyPolaczony());
    CHECK(m.testPolaczenie());

    // Czysta baza testowa
    CHECK(m.wykonaj("DROP SCHEMA public CASCADE"));
    CHECK(m.wykonaj("CREATE SCHEMA public"));
    CHECK(!m.czyBazaZainicjalizowana());
    CHECK(m.wersjaSchematu() == 0);

    // Brak katalogu ze skryptami -> błąd z wyjaśnieniem
    m.ustawKatalogiSQL({(tmp / "brak").u8string()});
    std::string raport;
    CHECK(!m.inicjalizujBaze(&raport) || !m.znajdzKatalogSQL().empty());

    // Inicjalizacja z prawdziwych skryptów; dwukrotnie (idempotentność)
    m.ustawKatalogiSQL({(tmp / "brak").u8string(), env("DM_TEST_SQL", "../sql")});
    CHECK(!m.znajdzKatalogSQL().empty());
    CHECK(m.inicjalizujBaze(&raport));
    if (!m.pobierzBlad().empty()) std::cerr << "  błąd: " << m.pobierzBlad() << "\n";
    CHECK(raport.find("schema.sql: OK") != std::string::npos);
    CHECK(raport.find("dane_startowe.sql: OK") != std::string::npos);
    CHECK(m.czyBazaZainicjalizowana());
    CHECK(m.wersjaSchematu() == ManagerBazyDanych::WYMAGANA_WERSJA_SCHEMATU);
    CHECK(m.inicjalizujBaze(&raport));
    {
        auto w = m.zapytanie("SELECT (SELECT count(*) FROM tbl_sklepy), (SELECT count(*) FROM tbl_kategorie)");
        CHECK(w && w->liczba(0, 0) == 10 && w->liczba(0, 1) > 30);
    }

    const InformacjeOBazie info = m.pobierzInformacje();
    CHECK(info.polaczono && info.zainicjalizowana && info.baza == us.bazaDanych);
    CHECK(info.wersjaSchematu == ManagerBazyDanych::WYMAGANA_WERSJA_SCHEMATU && !info.wersjaSerwera.empty());

    // Zapytania z parametrami, NULL, polskie znaki, SQL injection w parametrze
    CHECK(m.wykonaj("INSERT INTO tbl_elementy (symbol, producent, opis) VALUES ($1, $2, $3)",
                    {std::string("Dławik 10µH"), std::nullopt, std::string("'; DROP TABLE tbl_elementy; --")}));
    {
        auto w = m.zapytanie("SELECT symbol, producent, opis FROM tbl_elementy WHERE symbol = $1",
                             {std::string("Dławik 10µH")});
        CHECK(w && w->liczbaWierszy() == 1);
        CHECK(w && w->tekst(0, 0) == "Dławik 10µH");
        CHECK(w && w->czyNull(0, 1));
        CHECK(w && w->tekst(0, "opis") == "'; DROP TABLE tbl_elementy; --");
        CHECK(w && w->nazwaKolumny(2) == "opis" && w->indeksKolumny("brak") == -1);
        CHECK(w && w->tekst(5, 5).empty() && w->liczba(5, 5, 7) == 7); // poza zakresem jest bezpieczne
    }
    {
        auto w = m.zapytanie("SELECT symbol FROM fn_szukaj_elementow($1)", {std::string("dlawik")});
        CHECK(w && w->liczbaWierszy() == 1);
    }
    CHECK(!m.wykonaj("SELECT * FROM tabela_ktorej_nie_ma"));
    CHECK(m.pobierzBlad().find("tabela_ktorej_nie_ma") != std::string::npos);
    CHECK(m.wykonaj("SELECT 1")); // po błędzie połączenie nadal działa

    // Transakcje: wycofanie, zatwierdzenie, RAII
    PolaczenieBazy* pb = m.pobierzPolaczenie();
    {
        Transakcja t(*pb);
        CHECK(t.czyAktywna());
        CHECK(pb->wykonaj("INSERT INTO tbl_projekty (nazwa) VALUES ('wycofany')"));
    } // brak zatwierdzenia -> ROLLBACK
    CHECK(!pb->wTransakcji());
    {
        Transakcja t(*pb);
        CHECK(pb->wykonaj("INSERT INTO tbl_projekty (nazwa) VALUES ('zatwierdzony')"));
        CHECK(t.zatwierdz());
    }
    {
        auto w = m.zapytanie("SELECT count(*) FILTER (WHERE nazwa='wycofany'), count(*) FILTER (WHERE nazwa='zatwierdzony') FROM tbl_projekty");
        CHECK(w && w->liczba(0, 0) == 0 && w->liczba(0, 1) == 1);
    }
    CHECK(pb->rozpocznijTransakcje());
    CHECK(!pb->rozpocznijTransakcje());      // zagnieżdżenie jest błędem, nie zawiesza
    CHECK(!pb->wykonaj("SELECT bledne"));    // transakcja w stanie błędu...
    CHECK(pb->wycofajTransakcje());          // ...da się wycofać
    CHECK(m.wykonaj("SELECT 1"));

    // Triggery przez warstwę C++ (np. element dostaje linki do sklepów)
    {
        auto w = m.zapytanie("SELECT count(*) FROM tbl_elementy_sklepy");
        CHECK(w && w->liczba(0, 0) == 5);
    }

    // Zerwane połączenie jest odnawiane automatycznie
    {
        UstawieniaBazy us2 = us;
        PolaczenieBazy zabojca;
        CHECK(zabojca.polacz(us2.host, us2.port, us2.bazaDanych, us2.uzytkownik, us2.haslo));
        auto pid = m.zapytanie("SELECT pg_backend_pid()");
        CHECK(pid.has_value());
        CHECK(zabojca.wykonaj("SELECT pg_terminate_backend($1::int)", {pid->tekst(0, 0)}));
        // pierwsza próba po zerwaniu: albo działa dzięki odnowieniu, albo daje błąd, druga musi działać
        bool ok = m.wykonaj("SELECT 1") || m.wykonaj("SELECT 1");
        CHECK(ok);
        CHECK(m.czyPolaczony());
    }

    // Hasło ze spacjami i apostrofem (ucieczka w parametrach połączenia)
    {
        CHECK(m.wykonaj("DROP ROLE IF EXISTS dm_trudne_haslo"));
        CHECK(m.wykonaj("CREATE ROLE dm_trudne_haslo LOGIN PASSWORD 'a b\\'c'") ||
              m.wykonaj("CREATE ROLE dm_trudne_haslo LOGIN PASSWORD E'a b\\'c'"));
        UstawieniaBazy t = us;
        t.uzytkownik = "dm_trudne_haslo";
        t.haslo = "a b'c";
        std::string b;
        // zależnie od pg_hba może być odrzucone, ale nie z powodu błędnego parsowania parametrów
        bool ok = ManagerBazyDanych::testujUstawienia(t, b);
        CHECK(ok || b.find("invalid connection option") == std::string::npos);
        CHECK(b.find("missing \"=\"") == std::string::npos);
        m.wykonaj("DROP ROLE IF EXISTS dm_trudne_haslo");
    }

    // Skrypt SQL z BOM i polskimi znakami
    zapisz(tmp / "bom.sql", "\xEF\xBB\xBF" "CREATE TABLE tmp_test (t text); INSERT INTO tmp_test VALUES ('żółć');");
    CHECK(m.wykonajSkryptSQL((tmp / "bom.sql").u8string()));
    {
        auto w = m.zapytanie("SELECT t FROM tmp_test");
        CHECK(w && w->tekst(0, 0) == "żółć");
    m.wykonaj("DROP TABLE IF EXISTS tmp_test");
    }
    zapisz(tmp / "zly.sql", "CREATE TABLE a (x int); SELEKT 1;");
    CHECK(!m.wykonajSkryptSQL((tmp / "zly.sql").u8string()));
    CHECK(!m.czyTabelaIstnieje("a")); // skrypt jest wykonywany atomowo
    CHECK(!m.wykonajSkryptSQL((tmp / "nie_ma.sql").u8string()));
    zapisz(tmp / "pusty.sql", "  \n");
    CHECK(!m.wykonajSkryptSQL((tmp / "pusty.sql").u8string()));

    m.rozlacz();
    CHECK(!m.czyPolaczony());
    CHECK(!m.wykonaj("SELECT 1") || m.czyPolaczony()); // wykonaj() łączy ponownie wg ustawień
    m.rozlacz();
}


static void testMagazynu(const fs::path& tmp) {
    std::cout << "[magazyn: kategorie, elementy, CSV]\n";

    // Liczby nie mogą zależeć od ustawień regionalnych (program ustawia język polski)
    for (const char* nazwa : {"pl_PL.UTF-8", "pl_PL.utf8", "pl_PL", "Polish_Poland.1250"}) {
        if (std::setlocale(LC_ALL, nazwa)) break;
    }
    double x = 0;
    CHECK(tekstNaLiczbe("12,5", x) && x == 12.5);
    CHECK(tekstNaLiczbe(" 1 234,50 ", x) && x == 1234.5);
    CHECK(tekstNaLiczbe("0.25", x) && x == 0.25);
    CHECK(!tekstNaLiczbe("", x));
    CHECK(!tekstNaLiczbe("abc", x));
    CHECK(!tekstNaLiczbe("1.2.3", x));
    CHECK(!tekstNaLiczbe("12zł", x));
    CHECK(liczbaNaTekstKlasyczny(0.1) == "0.1");
    CHECK(liczbaNaTekstKlasyczny(1234.5) == "1234.5");

    // Parser ścieżek kategorii
    {
        const auto p = ImportKategorii::parsuj("\xEF\xBB\xBF# komentarz\r\n\r\nA / B / C\r\nD > E\r\n"
                                               "  Przetworniki ADC/DAC  \r\nF/G\r\n");
        CHECK(p.size() == 4);
        CHECK(p.size() == 4 && p[0] == std::vector<std::string>({"A", "B", "C"}));
        CHECK(p.size() == 4 && p[1] == std::vector<std::string>({"D", "E"}));
        CHECK(p.size() == 4 && p[2] == std::vector<std::string>({"Przetworniki ADC/DAC"}));
        CHECK(p.size() == 4 && p[3] == std::vector<std::string>({"F/G"}));
        CHECK(ImportKategorii::parsuj("# tylko komentarz\n\n").empty());
    }

    // CSV
    CHECK(EksportCSV::pole("abc") == "abc");
    CHECK(EksportCSV::pole("a;b") == "\"a;b\"");
    CHECK(EksportCSV::pole("a\"b") == "\"a\"\"b\"");
    CHECK(EksportCSV::pole("a\nb") == "\"a\nb\"");
    CHECK(EksportCSV::zbuduj({"x", "y"}, {{"1", "2;3"}}) == "x;y\r\n1;\"2;3\"\r\n");

    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    UstawieniaBazy us;
    us.host = env("DM_TEST_HOST", "localhost");
    us.port = std::atoi(env("DM_TEST_PORT", "5432").c_str());
    us.bazaDanych = env("DM_TEST_DB", "dm_test");
    us.uzytkownik = env("DM_TEST_USER", "postgres");
    us.haslo = env("DM_TEST_PASSWORD", "");
    m.ustawUstawienia(us);
    m.ustawKatalogiSQL({env("DM_TEST_SQL", "../sql")});
    CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());

    auto sprzatanie = [&] {
        m.wykonaj("DELETE FROM tbl_pozycje_projektow WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE symbol LIKE 'TEST\\_%')");
        m.wykonaj("DELETE FROM tbl_projekty WHERE nazwa = 'TEST_PROJEKT'");
        m.wykonaj("DELETE FROM tbl_transakcje WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE symbol LIKE 'TEST\\_%')");
        m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TEST\\_%'");
        m.wykonaj("DELETE FROM tbl_kategorie WHERE nazwa LIKE 'TEST\\_%' AND id_rodzica IS NOT NULL");
        m.wykonaj("DELETE FROM tbl_kategorie WHERE nazwa LIKE 'TEST\\_%'");
    };
    sprzatanie();

    LogikaMagazynu logika(m);

    // --- kategorie startowe: plik .txt musi odpowiadać temu, co tworzy dane_startowe.sql
    CHECK(logika.odswiezKategorie());
    const size_t liczbaKategorii = logika.kategorie().size();
    CHECK(liczbaKategorii >= 40);
    {
        ImportKategorii::Wynik w;
        std::string blad;
        CHECK(ImportKategorii::importujZPliku(logika, env("DM_TEST_SQL", "../sql") + "/kategorie_startowe.txt", w, blad));
        CHECK(w.sciezek > 30);
        CHECK(w.dodano == 0); // lista startowa = kategorie z dane_startowe.sql
        if (!blad.empty()) std::cerr << blad << "\n";
        CHECK(!ImportKategorii::importujZTekstu(logika, "# nic\n", w, blad));
        CHECK(!ImportKategorii::importujZPliku(logika, (tmp / "nie_ma.txt").u8string(), w, blad));
    }
    // porządek drzewa: rodzic przed dziećmi, pełne nazwy i sumy
    {
        const Kategoria* bierne = nullptr;
        for (const Kategoria& k : logika.kategorie()) {
            if (k.nazwa == "Elementy bierne") bierne = &k;
        }
        CHECK(bierne != nullptr);
        CHECK(bierne && bierne->poziom == 0 && bierne->pelnaNazwa == "Elementy bierne");
        for (size_t i = 0; i < logika.kategorie().size(); ++i) {
            const Kategoria& k = logika.kategorie()[i];
            if (!k.idRodzica) continue;
            const Kategoria* r = logika.znajdzKategorie(*k.idRodzica);
            CHECK(r != nullptr);
            if (r) {
                CHECK(k.pelnaNazwa == r->pelnaNazwa + " / " + k.nazwa);
                CHECK(k.poziom == r->poziom + 1);
            }
        }
    }

    // --- dodawanie / zmiana nazwy / przenoszenie / usuwanie kategorii
    auto glowna = logika.dodajKategorie(std::nullopt, "TEST_Glowna");
    CHECK(glowna.has_value());
    auto dziecko = glowna ? logika.dodajKategorie(glowna, "TEST_Dziecko") : std::nullopt;
    CHECK(dziecko.has_value());
    auto druga = logika.dodajKategorie(std::nullopt, "TEST_Druga");
    CHECK(druga.has_value());
    // wyzwalacz wartości pozycji: ilość × cena, przeliczana przy zmianie ilości i ceny
    {
        CHECK(m.wykonaj("INSERT INTO tbl_elementy (symbol, ilosc_dostepna, cena_jednostkowa) VALUES ('TEST_WARTOSC', 10, 0.35)"));
        auto w = m.zapytanie("SELECT wartosc_pozycji::text FROM tbl_elementy WHERE symbol = 'TEST_WARTOSC'");
        CHECK(w && w->tekst(0, 0) == "3.50");
        CHECK(m.wykonaj("UPDATE tbl_elementy SET ilosc_dostepna = 25 WHERE symbol = 'TEST_WARTOSC'"));
        w = m.zapytanie("SELECT wartosc_pozycji::text FROM tbl_elementy WHERE symbol = 'TEST_WARTOSC'");
        CHECK(w && w->tekst(0, 0) == "8.75");
        CHECK(m.wykonaj("UPDATE tbl_elementy SET cena_jednostkowa = NULL WHERE symbol = 'TEST_WARTOSC'"));
        w = m.zapytanie("SELECT wartosc_pozycji IS NULL FROM tbl_elementy WHERE symbol = 'TEST_WARTOSC'");
        CHECK(w && w->logiczna(0, 0));
        m.wykonaj("DELETE FROM tbl_elementy WHERE symbol = 'TEST_WARTOSC'");
    }
    // wyzwalacz numeracji: wiersz z jawnym, większym id podciąga sekwencję, więc kolejne dodanie z programu się udaje
    CHECK(m.wykonaj("INSERT INTO tbl_kategorie (id, nazwa) VALUES (900000, 'TEST_JawneId')"));
    auto poJawnym = logika.dodajKategorie(std::nullopt, "TEST_PoJawnymId");
    CHECK(poJawnym.has_value() && *poJawnym > 900000);
    if (poJawnym) CHECK(logika.usunKategorie(*poJawnym));
    m.wykonaj("DELETE FROM tbl_kategorie WHERE id = 900000");
    // numeracja id cofnięta względem danych (np. po imporcie z jawnymi numerami): dodanie musi się udać mimo to
    CHECK(m.wykonaj("SELECT setval('tbl_kategorie_id_seq', 1, false)"));
    auto poCofnieciu = logika.dodajKategorie(std::nullopt, "TEST_PoCofnieciuNumeracji");
    CHECK(poCofnieciu.has_value());
    if (poCofnieciu) CHECK(logika.usunKategorie(*poCofnieciu));
    CHECK(!logika.dodajKategorie(std::nullopt, "TEST_Glowna"));                 // duplikat
    CHECK(logika.pobierzBlad().find("już istnieje") != std::string::npos);
    CHECK(!logika.dodajKategorie(std::nullopt, "test_glowna"));                 // wielkość liter bez znaczenia
    CHECK(!logika.dodajKategorie(std::nullopt, "   "));                         // pusta nazwa
    CHECK(!logika.zmienNazweKategorii(*druga, "TEST_Glowna"));
    CHECK(logika.zmienNazweKategorii(*druga, "TEST_Druga zmieniona"));
    CHECK(!logika.przeniesKategorie(*glowna, dziecko));                          // cykl
    CHECK(!logika.przeniesKategorie(*glowna, glowna));
    CHECK(logika.przeniesKategorie(*dziecko, druga));
    CHECK(logika.odswiezKategorie());
    CHECK(logika.pelnaNazwaKategorii(*dziecko) == "TEST_Druga zmieniona / TEST_Dziecko");
    CHECK(!logika.usunKategorie(*druga));                                        // ma podkategorię
    CHECK(logika.przeniesKategorie(*dziecko, std::nullopt));
    CHECK(logika.odswiezKategorie());
    CHECK(logika.znajdzKategorie(*dziecko)->poziom == 0);
    CHECK(logika.przeniesKategorie(*dziecko, glowna));
    CHECK(logika.odswiezKategorie());
    CHECK(logika.pelnaNazwaKategorii(*dziecko) == "TEST_Glowna / TEST_Dziecko");

    // --- elementy
    Element e;
    e.symbol = "TEST_BC547";
    e.idKategorii = dziecko;
    e.producent = "Żółwik";
    e.opis = "Tranzystor NPN, mały sygnał";
    e.obudowa = "TO-92";
    e.iloscDostepna = 10;
    e.iloscMinimalna = 20;
    e.cena = 0.35;
    e.tagi = "tranzystor npn";
    auto id = logika.zapiszElement(e);
    CHECK(id.has_value());
    {
        auto w = logika.pobierzElement(id.value_or(0));
        CHECK(w.has_value());
        if (w) {
            CHECK(w->symbol == "TEST_BC547" && w->producent == "Żółwik");
            CHECK(w->iloscDostepna == 10 && w->iloscMinimalna == 20);
            CHECK(w->cena && *w->cena == 0.35);
            CHECK(w->waluta == "PLN");
            CHECK(w->idKategorii == dziecko);
            CHECK(w->kategoriaPelna == "TEST_Glowna / TEST_Dziecko");
            CHECK(w->niskiStan());
            CHECK(w->symbolProducenta.empty()); // pusty tekst = NULL = ""
        }
        auto n = m.zapytanie("SELECT count(*), min(typ_transakcji), min(ilosc_zmiana) FROM tbl_transakcje WHERE id_elementu = $1",
                             {std::to_string(id.value_or(0))});
        CHECK(n && n->liczba(0, 0) == 1 && n->tekst(0, 1) == "PRZYJECIE" && n->liczba(0, 2) == 10);
    }
    {   // walidacja
        Element zly;
        CHECK(!logika.zapiszElement(zly));                // brak symbolu
        zly.symbol = "TEST_zly";
        zly.iloscDostepna = -1;
        CHECK(!logika.zapiszElement(zly));
        zly.iloscDostepna = 0;
        zly.cena = -5;
        CHECK(!logika.zapiszElement(zly));
    }
    {   // edycja: zmiana ilości trafia do historii
        auto w = logika.pobierzElement(*id);
        CHECK(w.has_value());
        w->iloscDostepna = 7;
        w->opis = "Zmieniony opis";
        w->cena = std::nullopt;
        CHECK(logika.zapiszElement(*w).has_value());
        auto po = logika.pobierzElement(*id);
        CHECK(po && po->iloscDostepna == 7 && po->opis == "Zmieniony opis" && !po->cena);
        auto n = m.zapytanie("SELECT count(*), sum(ilosc_zmiana) FROM tbl_transakcje WHERE id_elementu = $1",
                             {std::to_string(*id)});
        CHECK(n && n->liczba(0, 0) == 2 && n->liczba(0, 1) == 7);
    }
    {   // wydanie i przyjęcie
        CHECK(!logika.zmienIlosc(*id, -100, "WYDANIE"));
        CHECK(logika.pobierzBlad().find("Niewystarczająca") != std::string::npos);
        CHECK(logika.pobierzElement(*id)->iloscDostepna == 7);
        CHECK(logika.zmienIlosc(*id, 5, "PRZYJECIE", "dostawa"));
        CHECK(logika.pobierzElement(*id)->iloscDostepna == 12);
        CHECK(logika.zmienIlosc(*id, -2, "WYDANIE"));
        CHECK(!logika.zmienIlosc(*id, 0, "KOREKTA"));
    }

    // --- wyszukiwanie i filtry
    Element drugi;
    drugi.symbol = "TEST_LM358";
    drugi.idKategorii = glowna;
    drugi.opis = "Wzmacniacz operacyjny, żółty znacznik";
    drugi.iloscDostepna = 100;
    CHECK(logika.zapiszElement(drugi).has_value());
    {
        std::vector<Element> lista;
        FiltrElementow f;
        f.tekst = "TEST_";
        CHECK(logika.pobierzElementy(f, lista) && lista.size() == 2);
        CHECK(lista.size() == 2 && lista[0].symbol == "TEST_BC547");   // sortowanie po symbolu
        f.tekst = "zolty";                                              // bez polskich znaków
        CHECK(logika.pobierzElementy(f, lista) && lista.size() == 1 && lista[0].symbol == "TEST_LM358");
        f.tekst = "ŻÓŁTY znacznik";                                     // wielkość liter, kilka słów
        CHECK(logika.pobierzElementy(f, lista) && lista.size() == 1);
        f.tekst = "zolty xyz";
        CHECK(logika.pobierzElementy(f, lista) && lista.empty());
        f.tekst = "TEST_'; DROP TABLE tbl_elementy; --";                // brak wstrzyknięcia SQL
        CHECK(logika.pobierzElementy(f, lista) && lista.empty());
        CHECK(m.czyTabelaIstnieje("tbl_elementy"));

        f = FiltrElementow();
        f.tekst = "TEST_";
        f.idKategorii = glowna;                                         // z podkategoriami
        CHECK(logika.pobierzElementy(f, lista) && lista.size() == 2);
        f.zPodkategoriami = false;
        CHECK(logika.pobierzElementy(f, lista) && lista.size() == 1 && lista[0].symbol == "TEST_LM358");
        f.idKategorii = dziecko;
        CHECK(logika.pobierzElementy(f, lista) && lista.size() == 1 && lista[0].symbol == "TEST_BC547");
    }
    // po przyjęciach i wydaniach BC547 ma 10 szt. przy minimum 20, więc jest na liście niskich stanów
    {
        std::vector<Element> lista;
        FiltrElementow f;
        f.tekst = "TEST_";
        f.tylkoNiskieStany = true;
        CHECK(logika.pobierzElementy(f, lista));
        CHECK(lista.size() == 1 && lista[0].symbol == "TEST_BC547");
        f.limit = 1;
        f.tylkoNiskieStany = false;
        CHECK(logika.pobierzElementy(f, lista) && lista.size() == 1);
    }

    // kategoria z elementami nie da się usunąć; sumy w drzewie
    CHECK(logika.odswiezKategorie());
    CHECK(logika.znajdzKategorie(*glowna)->liczbaElementow == 1);
    CHECK(logika.znajdzKategorie(*glowna)->liczbaElementowRazem == 2);
    CHECK(!logika.usunKategorie(*dziecko));
    CHECK(logika.pobierzBlad().find("elementy") != std::string::npos);

    // --- eksport CSV
    {
        std::vector<Element> lista;
        FiltrElementow f;
        f.tekst = "TEST_";
        CHECK(logika.pobierzElementy(f, lista));
        lista[0].cena = 1234.5;
        lista[0].opis = "z \"cudzysłowem\"; i średnikiem";
        std::string blad;
        const fs::path csv = tmp / "elementy.csv";
        CHECK(EksportCSV::zapiszElementy(csv.u8string(), lista, blad));
        const std::string tresc = wczytaj(csv);
        CHECK(tresc.compare(0, 3, "\xEF\xBB\xBF") == 0);
        CHECK(tresc.find("ID;Symbol;") != std::string::npos);
        CHECK(tresc.find("TEST_BC547") != std::string::npos);
        CHECK(tresc.find("\"z \"\"cudzysłowem\"\"; i średnikiem\"") != std::string::npos);
        CHECK(tresc.find(";1234,5;PLN;") != std::string::npos);
        CHECK(tresc.find("TEST_Glowna / TEST_Dziecko") != std::string::npos);
        CHECK(!EksportCSV::zapiszElementy((tmp / "nie_ma_katalogu" / "x.csv").u8string(), lista, blad));
        CHECK(!blad.empty());
    }

    // --- usuwanie elementów
    {
        // bez powiązań (tylko historia ilości) -> usunięty całkiem, razem z historią
        CHECK(logika.usunElement(*id) == WynikUsuniecia::Usuniety);
        CHECK(!logika.pobierzElement(*id).has_value());
        auto n = m.zapytanie("SELECT count(*) FROM tbl_transakcje WHERE id_elementu = $1", {std::to_string(*id)});
        CHECK(n && n->liczba(0, 0) == 0);

        // z powiązaniem w BOM -> archiwizacja (znika z listy, zostaje w bazie)
        std::vector<Element> lista;
        FiltrElementow f;
        f.tekst = "TEST_LM358";
        CHECK(logika.pobierzElementy(f, lista) && lista.size() == 1);
        const long long idLm = lista[0].id;
        CHECK(m.wykonaj("INSERT INTO tbl_projekty (nazwa) VALUES ('TEST_PROJEKT')"));
        CHECK(m.wykonaj("INSERT INTO tbl_pozycje_projektow (id_projektu, id_elementu, ilosc_wymagana) "
                        "SELECT p.id, $1::bigint, 3 FROM tbl_projekty p WHERE p.nazwa = 'TEST_PROJEKT'",
                        {std::to_string(idLm)}));
        CHECK(logika.usunElement(idLm) == WynikUsuniecia::Zarchiwizowany);
        CHECK(logika.pobierzElementy(f, lista) && lista.empty());
        auto k = m.zapytanie("SELECT czy_aktywny FROM tbl_elementy WHERE id = $1", {std::to_string(idLm)});
        CHECK(k && k->liczbaWierszy() == 1 && !k->logiczna(0, 0, true));
        CHECK(logika.usunElement(987654321) == WynikUsuniecia::Usuniety); // brak wiersza: nic do skasowania
    }

    // --- usuwanie kategorii po opróżnieniu
    CHECK(logika.usunKategorie(*dziecko));
    CHECK(!logika.usunKategorie(*glowna)); // zarchiwizowany element nadal jest w kategorii
    sprzatanie();
    CHECK(logika.odswiezKategorie());
    CHECK(logika.kategorie().size() == liczbaKategorii);

    // --- brak połączenia
    m.rozlacz();
    {
        std::vector<Element> lista;
        CHECK(!logika.pobierzElementy(FiltrElementow(), lista));
        CHECK(!logika.pobierzBlad().empty());
        CHECK(!logika.odswiezKategorie());
        CHECK(!logika.zapiszElement(Element{}).has_value());
    }
    std::setlocale(LC_ALL, "C");
}

static void testProjektow(const fs::path& tmp) {
    std::cout << "[projekty, BOM, wydawanie]\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    UstawieniaBazy us;
    us.host = env("DM_TEST_HOST", "localhost");
    us.port = std::atoi(env("DM_TEST_PORT", "5432").c_str());
    us.bazaDanych = env("DM_TEST_DB", "dm_test");
    us.uzytkownik = env("DM_TEST_USER", "postgres");
    us.haslo = env("DM_TEST_PASSWORD", "");
    m.ustawUstawienia(us);
    m.ustawKatalogiSQL({env("DM_TEST_SQL", "../sql")});
    CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());

    auto sprzatanie = [&] {
        m.wykonaj("DELETE FROM tbl_pozycje_projektow WHERE id_projektu IN (SELECT id FROM tbl_projekty WHERE nazwa LIKE 'TEST\\_P%')");
        m.wykonaj("DELETE FROM tbl_transakcje WHERE id_projektu IN (SELECT id FROM tbl_projekty WHERE nazwa LIKE 'TEST\\_P%')");
        m.wykonaj("DELETE FROM tbl_projekty WHERE nazwa LIKE 'TEST\\_P%'");
        m.wykonaj("DELETE FROM tbl_transakcje WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE symbol LIKE 'TESTP\\_%')");
        m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TESTP\\_%'");
    };
    sprzatanie();

    LogikaMagazynu mag(m);
    LogikaProjektow proj(m, mag);

    auto nowyElement = [&](const std::string& symbol, const std::string& wartosc, const std::string& obudowa, int ilosc) {
        Element e;
        e.symbol = symbol;
        e.wartosc = wartosc;
        e.obudowa = obudowa;
        e.iloscDostepna = ilosc;
        auto id = mag.zapiszElement(e);
        CHECK(id.has_value());
        return id.value_or(0);
    };
    const long long r10k = nowyElement("TESTP_R10K", "10 kΩ", "R0805", 5);
    const long long c100 = nowyElement("TESTP_C100N", "100nF", "0603", 100);
    const long long ne555 = nowyElement("TESTP_NE555", "", "DIP-8", 0);

    // --- dopasowanie (bez bazy, ale na prawdziwych elementach)
    {
        std::vector<Element> magazyn;
        FiltrElementow f;
        f.tekst = "TESTP_";
        CHECK(mag.pobierzElementy(f, magazyn));
        CHECK(magazyn.size() == 3);
        PozycjaBOM p;
        p.wartosc = "10k";
        p.obudowa = "Resistor_SMD:R_0805_2012Metric";
        auto k = DopasowanieBOM::znajdz(p, magazyn);
        CHECK(k.size() == 1 && k[0].idElementu == r10k && k[0].punkty == 80);
        p.obudowa = "R1206";
        k = DopasowanieBOM::znajdz(p, magazyn);
        CHECK(k.size() == 1 && k[0].punkty == 40);
        p.obudowa = "";
        k = DopasowanieBOM::znajdz(p, magazyn);
        CHECK(k.size() == 1 && k[0].punkty == 50);
        PozycjaBOM u;
        u.symbol = "testp_ne-555";
        k = DopasowanieBOM::znajdz(u, magazyn);
        CHECK(k.size() == 1 && k[0].idElementu == ne555 && k[0].punkty == 100);
        PozycjaBOM nic;
        nic.wartosc = "7805";
        CHECK(DopasowanieBOM::znajdz(nic, magazyn).empty());
    }

    // --- projekty
    Projekt pr;
    CHECK(!proj.zapiszProjekt(pr).has_value());  // brak nazwy
    pr.nazwa = "TEST_PROJEKT_A";
    pr.opis = "Zasilacz";
    pr.status = "NIEZNANY";
    CHECK(!proj.zapiszProjekt(pr).has_value());
    pr.status = "PLANOWANY";
    auto idA = proj.zapiszProjekt(pr);
    CHECK(idA.has_value());
    if (!idA) return;
    {
        auto odczyt = proj.pobierzProjekt(*idA);
        CHECK(odczyt && odczyt->nazwa == "TEST_PROJEKT_A" && odczyt->status == "PLANOWANY" && odczyt->liczbaPozycji == 0);
        odczyt->status = "W_TRAKCIE";
        CHECK(proj.zapiszProjekt(*odczyt).has_value());
        CHECK(proj.pobierzProjekt(*idA)->status == "W_TRAKCIE");
    }

    // --- lista części
    PozycjaProjektu poz;
    poz.idProjektu = *idA;
    poz.idElementu = r10k;
    poz.oznaczenia = "R2, R1";
    poz.wymagana = 3;
    CHECK(!proj.dodajPozycje(PozycjaProjektu{}).has_value());
    auto p1 = proj.dodajPozycje(poz);
    CHECK(p1.has_value());
    poz.oznaczenia = "R10";
    poz.wymagana = 2;
    auto p1b = proj.dodajPozycje(poz);  // ten sam element: sumuje
    CHECK(p1b && p1 && *p1b == *p1);
    poz.idElementu = c100;
    poz.oznaczenia = "C1";
    poz.wymagana = 4;
    CHECK(proj.dodajPozycje(poz).has_value());
    poz.idElementu = ne555;
    poz.oznaczenia = "";
    poz.wymagana = 1;
    CHECK(proj.dodajPozycje(poz).has_value());

    std::vector<PozycjaProjektu> lista;
    CHECK(proj.pobierzPozycje(*idA, lista));
    CHECK(lista.size() == 3);
    if (lista.size() == 3) {
        CHECK(lista[0].oznaczenia == "C1");
        CHECK(lista[1].oznaczenia == "R1, R2, R10");  // oznaczenia połączone i posortowane naturalnie
        CHECK(lista[1].wymagana == 5 && lista[1].dostepna == 5 && lista[1].brakuje() == 0);
        CHECK(lista[2].oznaczenia.empty() && lista[2].brakuje() == 1);  // NE555: brak w magazynie
    }
    CHECK(proj.pobierzProjekt(*idA)->liczbaPozycji == 3);
    CHECK(proj.pobierzProjekt(*idA)->liczbaBrakow == 1);

    std::vector<PozycjaProjektu> braki;
    CHECK(proj.pobierzBraki(*idA, braki));
    CHECK(braki.size() == 1 && braki[0].symbol == "TESTP_NE555" && braki[0].brakuje() == 1);

    // lista zakupów do CSV
    {
        const fs::path csv = tmp / "zakupy.csv";
        CHECK(proj.eksportujListeZakupow(csv.u8string(), *idA));
        const std::string tresc = wczytaj(csv);
        CHECK(tresc.compare(0, 3, "\xEF\xBB\xBF") == 0);
        CHECK(tresc.find("TESTP_NE555") != std::string::npos && tresc.find("TESTP_R10K") == std::string::npos);
        CHECK(tresc.find("TEST_PROJEKT_A") != std::string::npos);
    }

    // zmiana pozycji
    PozycjaProjektu zm = lista[2];
    zm.zamowiona = 1;
    zm.uwagi = "zamówione w sklepie";
    CHECK(proj.zapiszPozycje(zm));
    zm.wymagana = 0;
    CHECK(!proj.zapiszPozycje(zm));

    // --- wydawanie
    const long long idR = lista[1].id;
    CHECK(!proj.wydajDoProjektu(idR, 0));
    CHECK(!proj.wydajDoProjektu(idR, 6));  // potrzeba tylko 5
    CHECK(proj.pobierzBlad().find("5") != std::string::npos);
    CHECK(proj.wydajDoProjektu(idR, 2));
    CHECK(mag.pobierzElement(r10k)->iloscDostepna == 3);
    CHECK(!proj.wydajDoProjektu(idR, 4));  // zostało 3 do wydania, więc 4 to za dużo
    CHECK(proj.pobierzPozycje(*idA, lista));
    CHECK(lista[1].zuzyta == 2 && lista[1].doWydania() == 3 && lista[1].brakuje() == 0);
    // za mało w magazynie: ilość nie może zejść poniżej zera, nic się nie zmienia
    CHECK(mag.zmienIlosc(r10k, -2, "KOREKTA"));
    CHECK(!proj.wydajDoProjektu(idR, 2));
    CHECK(mag.pobierzElement(r10k)->iloscDostepna == 1);
    CHECK(proj.pobierzPozycje(*idA, lista));
    CHECK(lista[1].zuzyta == 2);  // wycofane razem z transakcją
    CHECK(mag.zmienIlosc(r10k, 2, "PRZYJECIE"));

    int wydano = 0;
    CHECK(proj.wydajWszystkoDostepne(*idA, &wydano));
    CHECK(wydano == 3 + 4);  // reszta R10K (3) + C100N (4); NE555 niedostępny
    CHECK(mag.pobierzElement(c100)->iloscDostepna == 96);
    CHECK(proj.pobierzPozycje(*idA, lista));
    CHECK(lista[2].zuzyta == 0 && lista[1].zuzyta == 5);
    CHECK(!proj.usunPozycje(lista[1].id));  // wydano już części
    CHECK(proj.usunPozycje(lista[2].id));    // NE555: nic nie wydano

    // --- import BOM
    Projekt pb;
    pb.nazwa = "TEST_PROJEKT_B";
    auto idB = proj.zapiszProjekt(pb);
    CHECK(idB.has_value());
    if (!idB) return;
    std::vector<WierszImportuBOM> wiersze(4);
    wiersze[0].pozycja.oznaczenia = "R1, R2";
    wiersze[0].pozycja.ilosc = 2;
    wiersze[0].akcja = WierszImportuBOM::Akcja::UzyjIstniejacego;
    wiersze[0].idElementu = r10k;
    wiersze[1].pozycja.oznaczenia = "U1";
    wiersze[1].pozycja.symbol = "TESTP_LM358";
    wiersze[1].pozycja.producent = "TI";
    wiersze[1].akcja = WierszImportuBOM::Akcja::UtworzNowy;
    wiersze[2].pozycja.oznaczenia = "C7";
    wiersze[2].pozycja.wartosc = "TESTP_1u";
    wiersze[2].pozycja.obudowa = "0805";
    wiersze[2].akcja = WierszImportuBOM::Akcja::UtworzNowy;
    wiersze[3].pozycja.oznaczenia = "X1";
    wiersze[3].akcja = WierszImportuBOM::Akcja::Pomin;
    WynikImportuDoProjektu wi;
    CHECK(!proj.importujBOM(*idB, wiersze, false, 0, &wi));  // mnożnik
    CHECK(proj.importujBOM(*idB, wiersze, false, 3, &wi));
    CHECK(wi.dodanoPozycji == 3 && wi.utworzonoElementow == 2 && wi.pominieto == 1 && wi.zsumowano == 0);
    CHECK(proj.pobierzPozycje(*idB, lista));
    CHECK(lista.size() == 3);
    {
        bool znaleziono = false;
        for (const auto& p : lista) {
            if (p.idElementu == r10k) {
                znaleziono = true;
                CHECK(p.wymagana == 6 && p.oznaczenia == "R1, R2");  // 2 sztuki x 3 płytki
            }
            if (p.symbol == "TESTP_1u 0805") CHECK(p.wartosc == "TESTP_1u" && p.obudowa == "0805");
        }
        CHECK(znaleziono);
    }
    // powtórny import bez zastępowania sumuje; z zastępowaniem czyści
    CHECK(proj.importujBOM(*idB, wiersze, false, 1, &wi));
    CHECK(wi.zsumowano == 3 && wi.dodanoPozycji == 0 && wi.utworzonoElementow == 0);
    CHECK(proj.importujBOM(*idB, wiersze, true, 1, &wi));
    CHECK(wi.usunieto == 3 && wi.dodanoPozycji == 3);
    CHECK(proj.pobierzPozycje(*idB, lista) && lista.size() == 3);
    // błąd w środku (brak elementu) nie zmienia listy
    wiersze[0].idElementu = 0;
    CHECK(!proj.importujBOM(*idB, wiersze, true, 1, &wi));
    CHECK(proj.pobierzPozycje(*idB, lista) && lista.size() == 3);
    // element utworzony z importu trzeba posprzątać
    m.wykonaj("DELETE FROM tbl_pozycje_projektow WHERE id_projektu = " + std::to_string(*idB));
    m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TESTP\\_%' AND id NOT IN (SELECT id_elementu FROM tbl_pozycje_projektow)"
              " AND symbol NOT IN ('TESTP_R10K','TESTP_C100N','TESTP_NE555')");

    // --- usuwanie projektów
    CHECK(proj.usunProjekt(*idB) == WynikUsuniecia::Usuniety);
    CHECK(!proj.pobierzProjekt(*idB).has_value());
    CHECK(proj.usunProjekt(*idA) == WynikUsuniecia::Zarchiwizowany);  // były wydania
    {
        std::vector<Projekt> wszystkie;
        CHECK(proj.pobierzProjekty(true, wszystkie));
        bool jest = false;
        for (const auto& p : wszystkie) jest = jest || p.id == *idA;
        CHECK(!jest);
        CHECK(proj.pobierzProjekty(false, wszystkie));
        jest = false;
        for (const auto& p : wszystkie) jest = jest || p.id == *idA;
        CHECK(jest);
    }
    CHECK(proj.usunProjekt(987654321) == WynikUsuniecia::Usuniety);

    sprzatanie();
    m.rozlacz();
    std::vector<Projekt> pustaLista;
    CHECK(!proj.pobierzProjekty(true, pustaLista));
    CHECK(proj.pobierzBlad().find("połączenia") != std::string::npos);
}

static void testRaportow(const fs::path& tmp) {
    std::cout << "[raporty]\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    UstawieniaBazy us;
    us.host = env("DM_TEST_HOST", "localhost");
    us.port = std::atoi(env("DM_TEST_PORT", "5432").c_str());
    us.bazaDanych = env("DM_TEST_DB", "dm_test");
    us.uzytkownik = env("DM_TEST_USER", "postgres");
    us.haslo = env("DM_TEST_PASSWORD", "");
    m.ustawUstawienia(us);
    m.ustawKatalogiSQL({env("DM_TEST_SQL", "../sql")});
    CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());

    auto sprzatanie = [&] {
        m.wykonaj("DELETE FROM tbl_pozycje_projektow WHERE id_projektu IN (SELECT id FROM tbl_projekty WHERE nazwa LIKE 'TEST\\_R%')");
        m.wykonaj("DELETE FROM tbl_transakcje WHERE id_projektu IN (SELECT id FROM tbl_projekty WHERE nazwa LIKE 'TEST\\_R%')");
        m.wykonaj("DELETE FROM tbl_projekty WHERE nazwa LIKE 'TEST\\_R%'");
        m.wykonaj("DELETE FROM tbl_transakcje WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE symbol LIKE 'TESTR\\_%')");
        m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TESTR\\_%'");
        m.wykonaj("DELETE FROM tbl_kategorie WHERE nazwa LIKE 'TEST\\_R%'");
    };
    sprzatanie();

    LogikaMagazynu mag(m);
    LogikaProjektow proj(m, mag);
    LogikaRaportow rap(m, mag, proj);

    CHECK(LogikaRaportow::formatKwoty(1234.5) == "1234,50");
    CHECK(LogikaRaportow::formatKwoty(0.005 * 3) == "0,01" || LogikaRaportow::formatKwoty(0.015) == "0,01" ||
          LogikaRaportow::formatKwoty(0.015) == "0,02");

    auto kat = mag.dodajKategorie(std::nullopt, "TEST_RAP");
    CHECK(kat.has_value());
    Element a;
    a.symbol = "TESTR_A";
    a.idKategorii = kat;
    a.iloscDostepna = 10;
    a.iloscMinimalna = 4;
    a.cena = 0.25;
    Element b = a;
    b.symbol = "TESTR_B";
    b.iloscDostepna = 1;
    b.iloscMinimalna = 6;
    b.cena = 2.0;
    Element c = a;
    c.symbol = "TESTR_C";
    c.cena = std::nullopt;
    CHECK(mag.zapiszElement(a).has_value());
    auto idB = mag.zapiszElement(b);
    CHECK(idB.has_value());
    CHECK(mag.zapiszElement(c).has_value());

    Raport r;
    CHECK(rap.zbuduj(RodzajRaportu::StanMagazynu, {}, r));
    CHECK(r.naglowki.size() == 10 && r.wyrownajDoPrawej.size() == 10 && r.naglowki[5] == "Miejsce");
    int znalezione = 0;
    for (const auto& w : r.wiersze) {
        if (w[0] == "TESTR_A") { ++znalezione; CHECK(w[7] == "0,25" && w[8] == "2,50" && w[6] == "10"); }
        if (w[0] == "TESTR_B") { ++znalezione; CHECK(w[8] == "2,00"); }
        if (w[0] == "TESTR_C") { ++znalezione; CHECK(w[7].empty() && w[8].empty()); }
    }
    CHECK(znalezione == 3);
    CHECK(!r.podsumowanie.empty() && r.podsumowanie[0].find("Elementów:") == 0);

    CHECK(rap.zbuduj(RodzajRaportu::NiskieStany, {}, r));
    bool jestB = false, jestA = false;
    for (const auto& w : r.wiersze) {
        if (w[0] == "TESTR_B") { jestB = true; CHECK(w[8] == "5"); }  // 6 - 1
        if (w[0] == "TESTR_A") jestA = true;
    }
    CHECK(jestB && !jestA);

    CHECK(rap.zbuduj(RodzajRaportu::WartoscWgKategorii, {}, r));
    bool jestKat = false;
    for (const auto& w : r.wiersze) {
        if (w[0] == "TEST_RAP") { jestKat = true; CHECK(w[1] == "3" && w[2] == "21"); CHECK(w[3].find("4,50 PLN") != std::string::npos); }
    }
    CHECK(jestKat);

    // projekt z brakami + wydanie, żeby historia i braki miały dane
    Projekt pr;
    pr.nazwa = "TEST_RAP_PROJEKT";
    auto idP = proj.zapiszProjekt(pr);
    CHECK(idP.has_value());
    if (idP && idB) {
        PozycjaProjektu poz;
        poz.idProjektu = *idP;
        poz.idElementu = *idB;
        poz.wymagana = 5;
        poz.oznaczenia = "X1-X5";
        auto idPoz = proj.dodajPozycje(poz);
        CHECK(idPoz.has_value());
        CHECK(proj.wydajDoProjektu(idPoz.value_or(0), 1));
        CHECK(rap.zbuduj(RodzajRaportu::BrakiWProjektach, {}, r));
        bool brak = false;
        for (const auto& w : r.wiersze) {
            if (w[1] == "TESTR_B") { brak = true; CHECK(w[0] == "TEST_RAP_PROJEKT" && w[6] == "4"); }
        }
        CHECK(brak);
        ParametryRaportu par;
        CHECK(rap.zbuduj(RodzajRaportu::HistoriaZmian, par, r));
        bool wyd = false;
        for (const auto& w : r.wiersze) {
            if (w[1] == "WYDANIE" && w[2] == "TESTR_B" && w[3] == "-1" && w[6] == "TEST_RAP_PROJEKT") wyd = true;
        }
        CHECK(wyd);
        par.dataOd = "2999-01-01";
        CHECK(rap.zbuduj(RodzajRaportu::HistoriaZmian, par, r) && r.wiersze.empty());
        par.dataOd = "2000-01-01";
        par.dataDo = "2999-01-01";
        CHECK(rap.zbuduj(RodzajRaportu::HistoriaZmian, par, r) && !r.wiersze.empty());
        par.dataOd = "x'; DROP TABLE tbl_elementy;--";
        CHECK(!rap.zbuduj(RodzajRaportu::HistoriaZmian, par, r));
        CHECK(!rap.pobierzBlad().empty());
        par.dataOd = "";
        par.dataDo = "";
        par.limitWierszy = 1;
        CHECK(rap.zbuduj(RodzajRaportu::HistoriaZmian, par, r) && r.wiersze.size() == 1 && r.ucieto);
    }

    // zapis: CSV i HTML
    CHECK(rap.zbuduj(RodzajRaportu::NiskieStany, {}, r));
    r.wiersze.push_back({"<b>\"zły\" & znak</b>", "", "", "", "", "0", "0", "0"});
    std::string blad;
    const fs::path csv = tmp / "raport.csv", html = tmp / "raport.html";
    CHECK(EksportRaport::zapiszCSV(csv.u8string(), r, blad));
    CHECK(wczytaj(csv).compare(0, 3, "\xEF\xBB\xBF") == 0);
    CHECK(EksportRaport::zapiszHTML(html.u8string(), r, "2026-10-11", blad));
    const std::string h = wczytaj(html);
    CHECK(h.find("&lt;b&gt;&quot;zły&quot; &amp; znak&lt;/b&gt;") != std::string::npos);
    CHECK(h.find("<b>\"zły\"") == std::string::npos);
    CHECK(h.find("charset=\"utf-8\"") != std::string::npos && h.find("Niskie stany") != std::string::npos);
    CHECK(!EksportRaport::zapiszHTML((tmp / "brak_katalogu" / "x.html").u8string(), r, "", blad) && !blad.empty());

    sprzatanie();
    m.rozlacz();
    CHECK(!rap.zbuduj(RodzajRaportu::StanMagazynu, {}, r));
    CHECK(rap.pobierzBlad().find("połączenia") != std::string::npos);
}

static void testSklepow(const fs::path& tmp) {
    (void)tmp;
    std::cout << "[sklepy]\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    UstawieniaBazy us;
    us.host = env("DM_TEST_HOST", "localhost");
    us.port = std::atoi(env("DM_TEST_PORT", "5432").c_str());
    us.bazaDanych = env("DM_TEST_DB", "dm_test");
    us.uzytkownik = env("DM_TEST_USER", "postgres");
    us.haslo = env("DM_TEST_PASSWORD", "");
    m.ustawUstawienia(us);
    m.ustawKatalogiSQL({env("DM_TEST_SQL", "../sql")});
    CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    CHECK(m.wersjaSchematu() == ManagerBazyDanych::WYMAGANA_WERSJA_SCHEMATU);

    auto sprzatanie = [&] {
        m.wykonaj("DELETE FROM tbl_elementy_sklepy WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE symbol LIKE 'TESTS\\_%')");
        m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TESTS\\_%'");
        m.wykonaj("DELETE FROM tbl_sklepy WHERE nazwa LIKE 'TESTS\\_%'");
        m.wykonaj("DELETE FROM tbl_kursy_walut WHERE waluta = 'CHF'");
    };
    sprzatanie();

    LogikaMagazynu mag(m);
    LogikaSklepow sk(m);

    // sklepy startowe mają szablony wyszukiwania
    std::vector<Sklep> wszystkie;
    CHECK(sk.pobierzSklepy(true, wszystkie));
    bool tme = false;
    for (const Sklep& s : wszystkie) if (s.nazwa == "TME") tme = s.szablonWyszukiwania.find("{q}") != std::string::npos;
    CHECK(tme);

    // parsowanie wiersza
    Sklep p; std::string blad;
    CHECK(LogikaSklepow::parsujWierszSklepu("TESTS_X; https://x.pl/ ;https://x.pl/s?q={q};eur;12,50;300", p, blad));
    CHECK(p.waluta == "EUR" && p.kosztDostawy == 12.5 && p.darmowaDostawaOd && *p.darmowaDostawaOd == 300);
    CHECK(LogikaSklepow::parsujWierszSklepu("TESTS_X\thttps://x.pl/", p, blad) && p.waluta == "PLN");
    CHECK(LogikaSklepow::parsujWierszSklepu("TESTS_X;;https://x.pl/szukaj?q={q}", p, blad) && p.urlBazowy == "https://x.pl/");
    CHECK(!LogikaSklepow::parsujWierszSklepu(";https://x.pl/", p, blad));
    CHECK(!LogikaSklepow::parsujWierszSklepu("TESTS_X;https://x.pl/;https://x.pl/s", p, blad));
    CHECK(!LogikaSklepow::parsujWierszSklepu("TESTS_X;https://x.pl/;;EURO", p, blad));
    CHECK(!LogikaSklepow::parsujWierszSklepu("TESTS_X;https://x.pl/;;PLN;abc", p, blad));
    CHECK(LogikaSklepow::parsujWierszSklepu("TESTS_X", p, blad) && p.urlBazowy.empty());

    // adres wyszukiwania
    Sklep sz; sz.szablonWyszukiwania = "https://s.pl/?q={q}&x=1";
    CHECK(LogikaSklepow::adresWyszukiwania(sz, "BC547 B/2") == "https://s.pl/?q=BC547%20B%2F2&x=1");
    CHECK(LogikaSklepow::adresWyszukiwania(Sklep(), "x").empty());

    // import listy
    WynikImportuSklepow wi;
    const std::string lista =
        "nazwa;adres strony;szablon wyszukiwania;waluta;koszt dostawy;darmowa dostawa od\n"
        "# komentarz\n"
        "TESTS_A;https://a.pl/;https://a.pl/szukaj?q={q};PLN;9,99;200\n"
        "TESTS_B;https://b.com/;;USD;5;\n"
        "\n"
        ";https://bez-nazwy.pl/\n"
        "TESTS_C;;https://c.pl/s?q={q}\n";
    CHECK(sk.importujSklepy(lista, wi));
    CHECK(wi.dodano == 3 && wi.zaktualizowano == 0 && wi.bledy.size() == 1);
    CHECK(wi.bledy.size() == 1 && wi.bledy[0].find("wiersz 6") == 0);
    WynikImportuSklepow wi2;
    CHECK(sk.importujSklepy("tests_a;;;EUR;3", wi2));   // ta sama nazwa, inna wielkość liter
    CHECK(wi2.dodano == 0 && wi2.zaktualizowano == 1);
    WynikImportuSklepow wi3;
    CHECK(sk.importujSklepy("TESTS_Z", wi3) && wi3.dodano == 0 && wi3.bledy.size() == 1);   // nowy sklep bez adresu
    CHECK(sk.pobierzSklepy(false, wszystkie));
    Sklep sa, sb;
    for (const Sklep& s : wszystkie) { if (s.nazwa == "TESTS_A") sa = s; if (s.nazwa == "TESTS_B") sb = s; }
    CHECK(sa.id > 0 && sa.waluta == "EUR" && sa.kosztDostawy == 3 && sa.szablonWyszukiwania.find("{q}") != std::string::npos);
    CHECK(sa.urlBazowy == "https://a.pl/" && sa.darmowaDostawaOd && *sa.darmowaDostawaOd == 200);
    CHECK(sb.id > 0 && sb.waluta == "USD" && !sb.darmowaDostawaOd);
    CHECK(sk.eksportujSklepy().find("TESTS_B;https://b.com/;;USD;5;") != std::string::npos);

    // zapis sklepu: walidacje
    Sklep n; n.nazwa = "TESTS_N"; n.urlBazowy = "https://n.pl/";
    n.waluta = "zl";
    CHECK(!sk.zapiszSklep(n));
    n.waluta = "pln";
    n.szablonWyszukiwania = "https://n.pl/s";
    CHECK(!sk.zapiszSklep(n) && sk.pobierzBlad().find("{q}") != std::string::npos);
    n.szablonWyszukiwania = "";
    n.kosztDostawy = -1;
    CHECK(!sk.zapiszSklep(n));
    n.kosztDostawy = 7.5;
    auto idN = sk.zapiszSklep(n);
    CHECK(idN.has_value());
    Sklep dup = n; dup.id = 0; dup.nazwa = "tests_n";
    CHECK(!sk.zapiszSklep(dup));
    auto wczytany = sk.pobierzSklep(*idN);
    CHECK(wczytany && wczytany->waluta == "PLN" && wczytany->kosztDostawy == 7.5);
    wczytany->priorytet = 9;
    wczytany->darmowaDostawaOd = 99.5;
    CHECK(sk.zapiszSklep(*wczytany).has_value());
    auto po = sk.pobierzSklep(*idN);
    CHECK(po && po->priorytet == 9 && po->darmowaDostawaOd && *po->darmowaDostawaOd == 99.5);
    CHECK(!sk.pobierzSklep(999999999).has_value());

    // elementy i linki
    auto kat = mag.dodajKategorie(std::nullopt, "TEST_SKL");
    (void)kat;
    Element e; e.symbol = "TESTS_E1"; e.iloscDostepna = 1;
    auto idE = mag.zapiszElement(e);
    CHECK(idE.has_value());
    LinkSklepu l; l.idElementu = *idE; l.idSklepu = sa.id;
    CHECK(!sk.zapiszLink(l));                         // brak adresu
    l.url = "ftp://x";
    CHECK(!sk.zapiszLink(l));                         // zły protokół
    l.url = "https://a.pl/produkt/1";
    l.cena = 2.5;
    auto idL = sk.zapiszLink(l);
    CHECK(idL.has_value());
    CHECK(!sk.zapiszLink(l));                         // ten sam sklep drugi raz
    // nowy element dostaje od wyzwalacza linki wyszukiwania do głównych sklepów; szukamy własnych
    std::vector<LinkSklepu> linki;
    auto dla = [&](long long idSklepu) -> const LinkSklepu* {
        for (const LinkSklepu& x : linki) if (x.idSklepu == idSklepu) return &x;
        return nullptr;
    };
    CHECK(sk.pobierzLinki(*idE, linki) && dla(sa.id));
    CHECK(dla(sa.id) && dla(sa.id)->nazwaSklepu == "TESTS_A" && dla(sa.id)->cena && *dla(sa.id)->cena == 2.5 &&
          dla(sa.id)->waluta == "EUR");
    CHECK(dla(sa.id) && !dla(sa.id)->ostatniaWeryfikacja.empty());

    LinkSklepu l2; l2.idElementu = *idE; l2.idSklepu = sb.id; l2.url = "https://b.com/x"; l2.domyslny = true;
    l2.minimalnaIlosc = 10;
    auto idL2 = sk.zapiszLink(l2);
    CHECK(idL2.has_value());
    l.id = *idL; l.domyslny = true; l.cena = 2.5;
    CHECK(sk.zapiszLink(l).has_value());              // zmiana na domyślny: drugi przestaje
    CHECK(sk.pobierzLinki(*idE, linki) && linki[0].id == *idL && linki[0].domyslny);
    int domyslnych = 0;
    for (const LinkSklepu& x : linki) domyslnych += x.domyslny;
    CHECK(domyslnych == 1);
    CHECK(dla(sb.id) && dla(sb.id)->minimalnaIlosc == 10 && !dla(sb.id)->cena);

    // ceny i historia
    std::vector<WpisHistoriiCeny> h;
    CHECK(sk.pobierzHistorie(*idL, h) && h.size() == 1 && h[0].zrodlo == "reczna");
    CHECK(sk.ustawCene(*idL, 2.5, "EUR", "", "strona"));          // ta sama cena tego samego dnia: bez nowego wpisu
    CHECK(sk.pobierzHistorie(*idL, h) && h.size() == 1);
    CHECK(sk.ustawCene(*idL, 2.2, "EUR", "Dostępny", "strona"));
    CHECK(sk.pobierzHistorie(*idL, h) && h.size() == 2 && h[0].cena == 2.2 && h[0].zrodlo == "strona");
    auto lk = sk.pobierzLink(*idL);
    CHECK(lk && lk->cena && *lk->cena == 2.2 && lk->status == "Dostępny");
    CHECK(!sk.ustawCene(*idL, -1, "EUR", "", "strona"));
    long long aktualne = 0;
    if (auto w = m.zapytanie("SELECT count(*) FROM tbl_historia_cen_sklepy WHERE id_elementu_sklepu = " + std::to_string(*idL) + " AND czy_aktualna"))
        aktualne = w->liczba(0, 0);
    CHECK(aktualne == 1);

    // oferty do zestawienia (tylko z ceną, tylko aktywne sklepy)
    std::vector<LinkSklepu> oferty;
    CHECK(sk.pobierzLinkiElementow({*idE}, oferty) && oferty.size() == 1 && oferty[0].idSklepu == sa.id);
    CHECK(sk.pobierzLinkiElementow({}, oferty) && oferty.empty());

    // kursy
    std::map<std::string, double> kursy;
    CHECK(sk.pobierzKursy(kursy) && kursy.count("PLN") && kursy.count("USD") && kursy.count("EUR"));
    CHECK(sk.zapiszKurs("chf", 4.65) && sk.pobierzKursy(kursy) && kursy["CHF"] == 4.65);
    CHECK(sk.zapiszKurs("CHF", 4.7) && sk.pobierzKursy(kursy) && kursy["CHF"] == 4.7);
    CHECK(!sk.zapiszKurs("CHF", 0) && !sk.zapiszKurs("PLN", 2) && !sk.zapiszKurs("zl", 1));

    // usuwanie: sklep z linkami jest tylko wyłączany
    CHECK(sk.usunSklep(sa.id) == WynikUsuniecia::Zarchiwizowany);
    auto wy = sk.pobierzSklep(sa.id);
    CHECK(wy && !wy->aktywny && wy->liczbaLinkow == 1);
    CHECK(sk.pobierzLinkiElementow({*idE}, oferty) && oferty.empty());   // wyłączony sklep znika z ofert
    CHECK(sk.usunSklep(*idN) == WynikUsuniecia::Usuniety);  // priorytet 9: bez automatycznych linków
    CHECK(sk.usunLink(*idL) && sk.usunLink(*idL2));
    CHECK(sk.pobierzLinki(*idE, linki) && !dla(sa.id) && !dla(sb.id));
    CHECK(sk.usunSklep(sa.id) == WynikUsuniecia::Usuniety);

    // historia kasuje się razem z linkiem
    long long zostalo = -1;
    if (auto w = m.zapytanie("SELECT count(*) FROM tbl_historia_cen_sklepy WHERE id_elementu_sklepu = " + std::to_string(*idL)))
        zostalo = w->liczba(0, 0);
    CHECK(zostalo == 0);

    sprzatanie();
    m.wykonaj("DELETE FROM tbl_kategorie WHERE nazwa = 'TEST_SKL'");

    // bez połączenia
    m.rozlacz();
    CHECK(!sk.pobierzSklepy(false, wszystkie) && sk.pobierzBlad().find("połączenia") != std::string::npos);
}

// ---------------------------------------------------------------------------
// Pomoc kontekstowa: parser, plik pola.txt, tabela tbl_pomoc_pol (v4)
// ---------------------------------------------------------------------------
static void testPomocy(const fs::path&) {
    std::cout << "== pomoc kontekstowa\n";
    PomocKontekstowa p;
    std::vector<std::string> uwagi;
    const int n = p.wczytajZTekstu(
        "\xEF\xBB\xBF# komentarz\n\nkl.a\tTytuł A\tOpis A\tkotwica-a\r\nkl.b\tB\tOpis B\n"
        "zly\tbez opisu\nkl.a\tA2\tOpis A2\tk2\n", &uwagi);
    CHECK(n == 3 && uwagi.size() == 1 && uwagi[0].find("wiersz 5") == 0);
    CHECK(p.liczba() == 2);
    const WpisPomocy* a = p.znajdz("kl.a");
    CHECK(a && a->tytul == "A2" && a->opis == "Opis A2" && a->kotwica == "k2");
    const WpisPomocy* b = p.znajdz("kl.b");
    CHECK(b && b->kotwica.empty());
    CHECK(p.znajdz("brak") == nullptr);
    CHECK(p.wczytajZPliku("/nie/ma/takiego.txt") == -1);

    // plik źródłowy opisów
    PomocKontekstowa plik;
    const std::string sciezka = env("DM_TEST_POMOC", "../pomoc/pola.txt");
    std::vector<std::string> bl;
    const int wczytano = plik.wczytajZPliku(sciezka, &bl);
    CHECK(wczytano > 40 && bl.empty());
    const WpisPomocy* sym = plik.znajdz("element.symbol");
    CHECK(sym && !sym->opis.empty() && sym->kotwica == "pole-symbol");

    // tabela w bazie, zasilona skryptem pomoc_pola.sql
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());   // poprzedni test rozłącza
    CHECK(m.inicjalizujBaze());
    PolaczenieBazy* pol = m.pobierzPolaczenie();
    CHECK(pol != nullptr);
    if (!pol) return;
    auto licz = [&] {
        auto o = pol->zapytanie("SELECT count(*) FROM tbl_pomoc_pol");
        return o ? std::atoi(o->tekst(0, 0).c_str()) : -1;
    };
    CHECK(licz() == wczytano);

    PomocKontekstowa zBazy;
    CHECK(zBazy.wczytajZBazy(m) == wczytano);
    const WpisPomocy* ds = zBazy.znajdz("element.symbol");
    CHECK(ds && ds->opis == sym->opis);

    // ręczna zmiana opisu ustawia flagę i przeżywa ponowną aktualizację struktury
    CHECK(m.wykonaj("UPDATE tbl_pomoc_pol SET opis = 'Mój opis' WHERE klucz = 'element.symbol'"));
    auto fl = pol->zapytanie("SELECT zmienione FROM tbl_pomoc_pol WHERE klucz = 'element.symbol'");
    CHECK(fl && fl->tekst(0, 0) == "t");
    CHECK(m.inicjalizujBaze());
    auto op = pol->zapytanie("SELECT opis, zmienione FROM tbl_pomoc_pol WHERE klucz = 'element.symbol'");
    CHECK(op && op->tekst(0, 0) == "Mój opis" && op->tekst(0, 1) == "t");
    PomocKontekstowa zmieniona;
    zmieniona.wczytajZTekstu("element.symbol\tx\tz pliku\tpole-symbol\n");
    zmieniona.wczytajZBazy(m);   // baza nadpisuje plik
    CHECK(zmieniona.znajdz("element.symbol")->opis == "Mój opis");

    // zwykła aktualizacja nadpisuje opisy nieruszane ręcznie
    CHECK(m.wykonaj("DELETE FROM tbl_pomoc_pol WHERE klucz IN ('element.symbol', 'element.tagi')"));
    CHECK(m.inicjalizujBaze());
    CHECK(licz() == wczytano);
    auto po = pol->zapytanie("SELECT opis, zmienione FROM tbl_pomoc_pol WHERE klucz = 'element.symbol'");
    CHECK(po && po->tekst(0, 0) == sym->opis && po->tekst(0, 1) == "f");
}

// ---------------------------------------------------------------------------
// Miejsce magazynowania (schemat 5)
// ---------------------------------------------------------------------------
static void testMiejsc(const fs::path&) {
    std::cout << "== miejsca magazynowania\n";
    auto p = MiejsceMagazynowe::parsuj("Kontener 1 szufladka A1/1");
    CHECK(p.kontener == "Kontener 1" && p.szuflada == "A1" && p.przegroda == "1");
    p = MiejsceMagazynowe::parsuj("Kontener 1, A1/1");
    CHECK(p.kontener == "Kontener 1" && p.szuflada == "A1" && p.przegroda == "1");
    p = MiejsceMagazynowe::parsuj("A1");
    CHECK(p.kontener.empty() && p.szuflada == "A1" && p.przegroda.empty());
    p = MiejsceMagazynowe::parsuj("Kontener 2 B12");
    CHECK(p.kontener == "Kontener 2" && p.szuflada == "B12");
    p = MiejsceMagazynowe::parsuj("K2/B3/4");
    CHECK(p.kontener == "K2" && p.szuflada == "B3" && p.przegroda == "4");
    p = MiejsceMagazynowe::parsuj("Regał 3 półka górna");
    CHECK(p.kontener == "Regał 3 półka górna" && p.szuflada.empty());
    CHECK(MiejsceMagazynowe::parsuj("   ").puste());
    CHECK((MiejsceMagazynowe{"Kontener 1", "A1", "1"}).naTekst() == "Kontener 1, A1/1");
    CHECK((MiejsceMagazynowe{"", "A1", ""}).naTekst() == "A1");
    CHECK((MiejsceMagazynowe{"Kontener 1", "", ""}).naTekst() == "Kontener 1");
    CHECK(MiejsceMagazynowe::parsuj(MiejsceMagazynowe{"Kontener 7", "C3", "2"}.naTekst()).naTekst() == "Kontener 7, C3/2");

    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    CHECK(m.wersjaSchematu() == ManagerBazyDanych::WYMAGANA_WERSJA_SCHEMATU);
    LogikaMagazynu mag(m);
    m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TESTM\\_%'");

    Element a; a.symbol = "TESTM_A"; a.wartosc = "10k"; a.ustawMiejsce({"TESTM Kontener 1", "A1", "1"});
    Element b; b.symbol = "TESTM_B"; b.wartosc = "22k"; b.ustawMiejsce({"TESTM Kontener 1", "A2", ""});
    Element c; c.symbol = "TESTM_C"; c.wartosc = "47k";   // bez miejsca
    auto ia = mag.zapiszElement(a), ib = mag.zapiszElement(b), ic = mag.zapiszElement(c);
    CHECK(ia && ib && ic);
    if (!ia || !ib || !ic) return;

    auto wa = mag.pobierzElement(*ia);
    CHECK(wa && wa->kontener == "TESTM Kontener 1" && wa->szuflada == "A1" && wa->przegroda == "1");
    CHECK(wa && wa->miejsceTekst() == "TESTM Kontener 1, A1/1");
    auto wc = mag.pobierzElement(*ic);
    CHECK(wc && wc->miejsce().puste() && wc->miejsceTekst().empty());

    // edycja miejsca
    wc->ustawMiejsce({"", "B7", ""});
    CHECK(mag.zapiszElement(*wc).has_value());
    wc = mag.pobierzElement(*ic);
    CHECK(wc && wc->kontener.empty() && wc->szuflada == "B7");

    // wyszukiwanie po szufladzie, po "A1/1" i po kontenerze
    auto znajdz = [&](const std::string& tekst) {
        FiltrElementow f; f.tekst = tekst;
        std::vector<Element> w;
        mag.pobierzElementy(f, w);
        std::vector<std::string> sym;
        for (const Element& e : w) if (e.symbol.rfind("TESTM_", 0) == 0) sym.push_back(e.symbol);
        return sym;
    };
    CHECK(znajdz("testm kontener 1").size() == 2);
    CHECK(znajdz("A1/1") == std::vector<std::string>{"TESTM_A"});
    CHECK(znajdz("b7") == std::vector<std::string>{"TESTM_C"});

    // podpowiedzi
    const auto kontenery = mag.pobierzKontenery();
    CHECK(std::find(kontenery.begin(), kontenery.end(), "TESTM Kontener 1") != kontenery.end());
    const auto szuflady = mag.pobierzSzuflady("TESTM Kontener 1");
    CHECK(szuflady == (std::vector<std::string>{"A1/1", "A2"}));
    CHECK(mag.pobierzSzuflady("").size() >= 1);   // elementy bez kontenera: B7

    // zmiana nazwy kontenera
    auto ile = mag.zmienNazweKontenera("TESTM Kontener 1", "TESTM Kontener 9");
    CHECK(ile && *ile == 2);
    wa = mag.pobierzElement(*ia);
    CHECK(wa && wa->kontener == "TESTM Kontener 9" && wa->szuflada == "A1");
    CHECK(!mag.zmienNazweKontenera("", "x").has_value());

    // CSV: miejsce w ostatnich kolumnach
    { auto nag = EksportCSV::naglowkiElementow(); CHECK(nag.size() >= 3 && nag[nag.size() - 3] == "Przegroda"); }
    std::vector<Element> lista{*wa};
    { auto w0 = EksportCSV::wierszeElementow(lista)[0]; CHECK(w0.size() >= 3 && w0[w0.size() - 3] == "1"); }

    m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TESTM\\_%'");
}

// ---------------------------------------------------------------------------
// Import zestawów elementów (generator szeregów, CSV)
// ---------------------------------------------------------------------------
static void testImportuElementow(const fs::path&) {
    std::cout << "== import elementów\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    LogikaMagazynu mag(m);
    ImportElementow imp(mag);
    auto sprzatanie = [&] {
        m.wykonaj("DELETE FROM tbl_transakcje WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE obudowa = 'TESTI' OR symbol LIKE 'TESTI\\_%')");
        m.wykonaj("DELETE FROM tbl_elementy_sklepy WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE obudowa = 'TESTI' OR symbol LIKE 'TESTI\\_%')");
        m.wykonaj("DELETE FROM tbl_elementy WHERE obudowa = 'TESTI' OR symbol LIKE 'TESTI\\_%'");
        for (int i = 0; i < 4; ++i)
            m.wykonaj("DELETE FROM tbl_kategorie k WHERE k.nazwa LIKE 'TESTI%' AND NOT EXISTS (SELECT 1 FROM tbl_kategorie c WHERE c.id_rodzica = k.id)");
    };
    sprzatanie();

    // rozbijanie ścieżek kategorii
    CHECK((ImportElementow::rozbijSciezke("A / B > C") == std::vector<std::string>{"A", "B", "C"}));
    CHECK((ImportElementow::rozbijSciezke("Przetworniki ADC/DAC") == std::vector<std::string>{"Przetworniki ADC/DAC"}));
    CHECK(ImportElementow::rozbijSciezke("  ").empty());

    SzeregiE::ParametrySzeregu p;
    p.obudowa = "TESTI"; p.od = 100; p.doo = 1000; p.ilosc = 10; p.minimum = 3; p.kategoria = "TESTI Rezystory / SMD";
    p.miejsce = {"TESTI Kontener", "A1", ""}; p.szufladaNaDekade = true;
    auto gen = SzeregiE::generujSzereg(p);
    CHECK(gen.size() == 25);

    WynikImportuElementow w;
    CHECK(imp.wykonaj(gen, TrybDuplikatow::Pomin, w));
    CHECK(w.dodano == 25 && w.pominieto == 0 && w.bledy.empty() && w.utworzonoKategorii == 2);
    auto e = mag.znajdzPoSymbolu("r-470r-testi-5%");          // bez rozróżniania wielkości liter
    CHECK(e && e->iloscDostepna == 10 && e->iloscMinimalna == 3 && e->tolerancja == "5%" && e->wartosc == "470");
    CHECK(e && e->kontener == "TESTI Kontener" && e->szuflada == "A1" && e->kategoriaPelna == "TESTI Rezystory / SMD");
    auto e1k = mag.znajdzPoSymbolu("R-1K-TESTI-5%");
    CHECK(e1k && e1k->szuflada == "A2");
    // stan początkowy zapisany w historii
    auto hist = m.zapytanie("SELECT count(*) FROM tbl_transakcje WHERE id_elementu = " + std::to_string(e ? e->id : 0) + " AND typ_transakcji = 'PRZYJECIE'");
    CHECK(hist && hist->liczba(0, 0) == 1);

    // ponowny import: nic się nie dubluje
    CHECK(imp.wykonaj(gen, TrybDuplikatow::Pomin, w));
    CHECK(w.dodano == 0 && w.pominieto == 25 && w.utworzonoKategorii == 0);
    CHECK(mag.pobierzSymbole().count("r-100r-testi-5%") == 1);

    // dodanie ilości
    CHECK(imp.wykonaj(gen, TrybDuplikatow::DodajIlosc, w));
    CHECK(w.zsumowano == 25 && w.dodano == 0);
    e = mag.znajdzPoSymbolu("R-470R-TESTI-5%");
    CHECK(e && e->iloscDostepna == 20);

    // aktualizacja danych bez zmiany stanu, tylko niepuste pola
    SzeregiE::ParametrySzeregu p2 = p;
    p2.tolerancja = "1%"; p2.ilosc = 99; p2.producent = "Yageo"; p2.wzorSymbolu = "R-{rkm}-{obudowa}-5%";
    p2.miejsce = {"", "", ""};
    auto gen2 = SzeregiE::generujSzereg(p2);
    CHECK(imp.wykonaj(gen2, TrybDuplikatow::Aktualizuj, w));
    CHECK(w.zaktualizowano == 25);
    e = mag.znajdzPoSymbolu("R-470R-TESTI-5%");
    CHECK(e && e->iloscDostepna == 20 && e->tolerancja == "1%" && e->producent == "Yageo" && e->szuflada == "A1");

    // CSV: pozycje błędne są raportowane, poprawne importowane; brakujące kategorie powstają
    auto csv = ImportCSVElementow::parsuj(
        "Symbol;Wartość;Obudowa;Ilość;Kategoria;Miejsce\n"
        "TESTI_BC547;;TO-92;25;TESTI Półprzewodniki / Tranzystory;Kontener 2 szufladka C3/1\n"
        ";;;5;;\n"
        "TESTI_BC557;;TO-92;abc;;\n");
    CHECK(csv.blad.empty() && csv.pozycje.size() == 3);
    CHECK(imp.wykonaj(csv.pozycje, TrybDuplikatow::Pomin, w));
    CHECK(w.dodano == 1 && w.bledy.size() == 2 && w.utworzonoKategorii == 2);
    CHECK(w.bledy.size() == 2 && w.bledy[0].find("wiersz 3") == 0 && w.bledy[1].find("wiersz 4") == 0);
    auto bc = mag.znajdzPoSymbolu("TESTI_BC547");
    CHECK(bc && bc->iloscDostepna == 25 && bc->kontener == "Kontener 2" && bc->szuflada == "C3" && bc->przegroda == "1");
    CHECK(bc && bc->kategoriaPelna == "TESTI Półprzewodniki / Tranzystory");
    CHECK(!mag.znajdzPoSymbolu("TESTI_BC557").has_value());

    sprzatanie();
}

// ---------------------------------------------------------------------------
// Katalog elementów
// ---------------------------------------------------------------------------
static void testObudow(const fs::path&) {
    std::cout << "== obudowy\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    CHECK(m.wersjaSchematu() >= 8);
    LogikaMagazynu mag(m);
    LogikaObudow ob(m);
    auto sprzatanie = [&] {
        m.wykonaj("DELETE FROM tbl_transakcje WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE symbol LIKE 'TESTO\\_%')");
        m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TESTO\\_%'");
        m.wykonaj("DELETE FROM tbl_obudowy WHERE nazwa ILIKE 'TESTO%' OR nazwa = 'nowa-obudowa'");
    };
    sprzatanie();

    CHECK(LogikaObudow::klucz("TESTO-220 / AH") == "testo220ah");
    CHECK(LogikaObudow::rozbijTekst(" R7.5 ,R10; ,R15L;; ") == (std::vector<std::string>{"R7.5", "R10", "R15L"}));
    CHECK(LogikaObudow::zlozTekst({"R7.5", "R10"}) == "R7.5, R10");

    Obudowa o;
    o.nazwa = "TESTO-220"; o.montaz = "THT"; o.liczbaPinow = 3; o.mocStratW = 2.5; o.napiecieMaxV = 400; o.rozstaw = "2,54 mm";
    o.rodzina = "TO-220"; o.wariant = "AH";
    auto id = ob.zapisz(o);
    CHECK(id.has_value());
    auto odczyt = ob.pobierzObudowe(id.value_or(0));
    CHECK(odczyt && odczyt->nazwa == "TESTO-220" && odczyt->liczbaPinow == 3 && odczyt->montaz == "THT");
    CHECK(odczyt && odczyt->mocStratW && *odczyt->mocStratW == 2.5 && odczyt->napiecieMaxV && *odczyt->napiecieMaxV == 400);
    CHECK(odczyt && odczyt->rodzina == "TO-220" && odczyt->wariant == "AH" && odczyt->liczbaElementow == 0);

    // nazwa bez rozróżnienia wielkości liter i znaków specjalnych
    Obudowa dubel; dubel.nazwa = "testo220";
    CHECK(!ob.zapisz(dubel) && !ob.pobierzBlad().empty());

    // element wiele obudów: tekst "a, b" rozbija trigger na relację, nowe obudowy trafiają do słownika
    Element e1; e1.symbol = "TESTO_A"; e1.obudowa = "testo220"; e1.iloscDostepna = 1;
    Element e2; e2.symbol = "TESTO_B"; e2.obudowa = "TESTO-220 ; nowa-obudowa, TESTO220"; e2.iloscDostepna = 1;
    Element e3; e3.symbol = "TESTO_C"; e3.obudowa = "TESTOinna"; e3.iloscDostepna = 1;
    auto i1 = mag.zapiszElement(e1), i2 = mag.zapiszElement(e2), i3 = mag.zapiszElement(e3);
    CHECK(i1 && i2 && i3);
    auto z1 = ob.znajdz("testo-220");
    CHECK(z1 && z1->id == *id && z1->liczbaElementow == 2);
    CHECK(ob.znajdz("TESTO-nowa-obudowa").has_value() == false);   // nazwa to "nowa-obudowa" (bez prefiksu)
    CHECK(ob.znajdz("nowa obudowa").has_value());
    CHECK(!ob.znajdz(""));
    {
        auto odp = m.pobierzPolaczenie()->zapytanie("SELECT obudowa, (SELECT count(*) FROM tbl_elementy_obudowy WHERE id_elementu = e.id) FROM tbl_elementy e WHERE id = $1::bigint",
                                                    {std::to_string(*i2)});
        CHECK(odp && odp->liczbaWierszy() == 1);
        if (odp && odp->liczbaWierszy() == 1) {
            CHECK(odp->tekst(0, 0) == "TESTO-220, nowa-obudowa");   // tekst kanoniczny, bez dubla TESTO220
            CHECK(odp->liczba(0, 1) == 2);
        }
        auto odp1 = m.pobierzPolaczenie()->zapytanie("SELECT obudowa FROM tbl_elementy WHERE id = $1::bigint", {std::to_string(*i1)});
        CHECK(odp1 && odp1->tekst(0, 0) == "TESTO-220");   // nazwa ze słownika
        auto el = mag.pobierzElement(*i2);
        CHECK(el && el->obudowa == "TESTO-220, nowa-obudowa");
    }
    auto z = ob.zTekstu("TESTO-220, nowa-obudowa, brak");
    CHECK(z.size() == 2);

    // zmiana nazwy w słowniku odświeża teksty elementów, usunięcie wypina obudowę
    {
        Obudowa zm = *ob.pobierzObudowe(*id);
        zm.nazwa = "TESTO-220X";
        CHECK(ob.zapisz(zm).has_value());
        auto el = mag.pobierzElement(*i2);
        CHECK(el && el->obudowa == "TESTO-220X, nowa-obudowa");
        zm.nazwa = "TESTO-220";
        CHECK(ob.zapisz(zm).has_value());
    }

    std::vector<Obudowa> lista;
    CHECK(ob.pobierz("TESTO", lista) && lista.size() >= 2);
    CHECK(ob.pobierz("TO-220", lista) && lista.size() == 1);   // szukanie po rodzinie
    CHECK(ob.pobierz("nie ma takiej", lista) && lista.empty());

    // uzupełnienie słownika z tekstów (katalog): nie dubluje istniejących
    CHECK(ob.uzupelnijZElementow() >= 0);
    m.wykonaj("DELETE FROM tbl_obudowy WHERE nazwa = 'nowa-obudowa'");
    {
        auto el = mag.pobierzElement(*i2);
        CHECK(el && el->obudowa == "TESTO-220");   // po usunięciu obudowy ze słownika znika z elementu
    }

    // import z biblioteki Eagle: każdy pakiet to osobna obudowa
    std::string blad;
    const std::string xml =
        "<eagle><drawing><library><packages>"
        "<package name=\"TESTO247AH\"><description>Power, 3W, grid 5,08 mm</description><pad name=\"1\"/><pad name=\"2\"/></package>"
        "<package name=\"TESTO247AV\"><description>Power</description><pad name=\"1\"/></package>"
        "</packages><devicesets>"
        "<deviceset name=\"TESTOBD437\" prefix=\"Q\"><description>NPN</description><devices><device name=\"\" package=\"TESTO247AH\"/></devices></deviceset>"
        "<deviceset name=\"TESTOZ*\" prefix=\"Q\"><devices><device name=\"A\" package=\"TESTO247AH\"/><device name=\"B\" package=\"TESTO247AV\"/></devices></deviceset>"
        "</devicesets></library></drawing></eagle>";
    auto lib = ImportLBR::parsuj(xml, blad);
    CHECK(lib.has_value());
    WynikImportuObudow w;
    if (lib) {
        CHECK(ob.importuj(*lib, false, w));
        CHECK(w.dodano == 2 && w.bledy.empty() && w.typowych == 3);
        {
            auto ah = ob.znajdz("TESTO247AH");
            CHECK(ah.has_value());
            if (ah) {
                const auto typ = ob.typowe(ah->id);
                CHECK(typ.size() == 2 && typ[0].zestaw == "TESTOBD437" && typ[1].zestaw == "TESTOZA" && typ[0].prefiks == "Q");
            }
            // podpowiedź: symbol równy zestawowi, z dopiskiem (BD437G) i symbol nieznany
            auto p1 = ob.podpowiedzi("testobd437");
            CHECK(p1.size() == 1 && p1[0].nazwa == "TESTO247AH");
            auto p2 = ob.podpowiedzi("TESTOBD437G");
            CHECK(p2.size() == 1 && p2[0].nazwa == "TESTO247AH");
            CHECK(ob.podpowiedzi("TESTOZB").size() == 1 && ob.podpowiedzi("TESTOZB")[0].nazwa == "TESTO247AV");
            CHECK(ob.podpowiedzi("TESTONIEMA").empty() && ob.podpowiedzi("").empty());
            // te same dane drugi raz: bez duplikatów typowych
            WynikImportuObudow w2;
            CHECK(ob.importuj(*lib, false, w2) && w2.dodano == 0);
            if (ah) CHECK(ob.typowe(ah->id).size() == 2);
        }
        auto t = ob.znajdz("TESTO247AH");
        CHECK(t && t->mocStratW && *t->mocStratW == 3 && t->rozstaw == "5,08 mm" && t->montaz == "THT" && t->liczbaPinow == 2);
        CHECK(ob.importuj(*lib, false, w) && w.dodano == 0 && w.uzupelniono == 0);   // drugi raz: bez zmian
    }
    // footprint z BOM -> obudowa ze słownika (rozmiar 01005 jest w danych testowych tylko u nas)
    {
        Obudowa chip; chip.nazwa = "TESTOC01005";
        CHECK(ob.zapisz(chip).has_value());
        auto r1 = ob.rozwiazStopke("Capacitor_SMD:C_01005_0402Metric");
        CHECK(r1 && r1->nazwa == "TESTOC01005");             // jedyna obudowa o kodzie 01005
        auto r2 = ob.rozwiazStopke("testo-c-01005");
        CHECK(r2 && r2->nazwa == "TESTOC01005");             // dokładnie po kluczu
        Obudowa druga; druga.nazwa = "TESTOR01005";
        CHECK(ob.zapisz(druga).has_value());
        CHECK(!ob.rozwiazStopke("01005"));                   // dwie możliwości i żadna nie ma samego kodu: niejednoznaczne
        auto r3 = ob.rozwiazStopke("TESTOC_01005");          // dokładnie po kluczu
        CHECK(r3 && r3->nazwa == "TESTOC01005");
        CHECK(!ob.rozwiazStopke("") && !ob.rozwiazStopke("Zupelnie_Nieznana_Obudowa_999"));
    }
    // usuwanie
    CHECK(ob.usun(*id));
    CHECK(!ob.znajdz("TESTO220"));

    // --- rezystor 10k z wieloma obudowami (rozstaw 7,5 i 10 mm) to jedna część w projekcie
    LogikaProjektow proj(m, mag);
    {
        Element e; e.symbol = "TESTO_R10K"; e.wartosc = "10k"; e.obudowa = "TESTOR7.5, TESTOR10, TESTOR15L"; e.iloscDostepna = 100;
        auto ide = mag.zapiszElement(e);
        CHECK(ide.has_value());
        std::vector<Element> magazyn;
        FiltrElementow f; f.tekst = "TESTO_R10K";
        CHECK(mag.pobierzElementy(f, magazyn) && magazyn.size() == 1);
        CHECK(magazyn.size() == 1 && magazyn[0].obudowa == "TESTOR7.5, TESTOR10, TESTOR15L");
        PozycjaBOM p;
        p.wartosc = "10k";
        for (const char* ob2 : {"TESTOR7.5", "TESTOR10", "testor-15l"}) {
            p.obudowa = ob2;
            auto k = DopasowanieBOM::znajdz(p, magazyn);
            CHECK(k.size() == 1 && k[0].punkty == 80);
        }
        p.obudowa = "TESTOR20";   // spoza listy
        auto k = DopasowanieBOM::znajdz(p, magazyn);
        CHECK(k.size() == 1 && k[0].punkty == 40);

        // import listy części: obie pozycje (7,5 i 10 mm) wskazują ten sam element, więc w projekcie jest jedna pozycja
        Projekt pr; pr.nazwa = "TESTO_PROJEKT";
        auto idp = proj.zapiszProjekt(pr);
        CHECK(idp.has_value());
        if (idp && ide) {
            std::vector<WierszImportuBOM> wi2(2);
            wi2[0].pozycja.wartosc = "10k"; wi2[0].pozycja.obudowa = "TESTOR7.5"; wi2[0].pozycja.oznaczenia = "R1, R2"; wi2[0].pozycja.ilosc = 2;
            wi2[1].pozycja.wartosc = "10k"; wi2[1].pozycja.obudowa = "TESTOR10"; wi2[1].pozycja.oznaczenia = "R3"; wi2[1].pozycja.ilosc = 1;
            for (auto& x : wi2) { x.akcja = WierszImportuBOM::Akcja::UzyjIstniejacego; x.idElementu = *ide; }
            WynikImportuDoProjektu wyn;
            CHECK(proj.importujBOM(*idp, wi2, false, 1, &wyn));
            CHECK(wyn.dodanoPozycji == 1 && wyn.zsumowano == 1);
            std::vector<PozycjaProjektu> lp;
            CHECK(proj.pobierzPozycje(*idp, lp) && lp.size() == 1);
            if (lp.size() == 1) CHECK(lp[0].wymagana == 3);
            proj.usunProjekt(*idp);
        }
    }
    // migracja: istniejący tekst obudowy po aktualizacji schematu trafia do relacji (trigger robi to samo przy zapisie)
    sprzatanie();
}

static void testKsiazek(const fs::path&) {
    std::cout << "== literatura\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    CHECK(m.wersjaSchematu() >= 9);
    LogikaKsiazek lk(m);
    auto sprzatanie = [&] { m.wykonaj("DELETE FROM tbl_ksiazki WHERE tytul LIKE 'TESTK %'"); };
    sprzatanie();

    CHECK(LogikaKsiazek::tytulZNazwyPliku("Sztuka_elektroniki.v2.pdf") == "Sztuka elektroniki v2");
    CHECK(LogikaKsiazek::tytulZNazwyPliku("  a__b.epub") == "a b");

    Ksiazka k; k.tytul = "TESTK Lampy w audio"; k.autor = "Jan Kowalski"; k.rok = 1999; k.tagi = "lampy, wzmacniacze"; k.sciezka = "/tmp/testk_lampy.pdf";
    auto id = lk.zapisz(k);
    CHECK(id.has_value());
    auto odczyt = lk.pobierzKsiazke(id.value_or(0));
    CHECK(odczyt && odczyt->tytul == k.tytul && odczyt->rok == 1999 && odczyt->strony == 0 && odczyt->zaindeksowano.empty());
    Ksiazka bez; bez.tytul = "";
    CHECK(!lk.zapisz(bez));
    Ksiazka dubel; dubel.tytul = "TESTK Inna"; dubel.sciezka = "/TMP/testk_lampy.PDF";
    CHECK(!lk.zapisz(dubel) && !lk.pobierzBlad().empty());   // ta sama ścieżka

    std::vector<Ksiazka> lista;
    CHECK(lk.pobierz("kowalski", lista) && lista.size() == 1);
    CHECK(lk.pobierz("WZMACNIACZE", lista) && lista.size() == 1);
    CHECK(lk.pobierz("TESTK nie ma", lista) && lista.empty());

    // import: pomija istniejące, bierze nowe
    {
        auto csv = KsiazkiCSV::parsuj("\xEF\xBB\xBFTytuł;Autor;Rok;Ścieżka\n\"TESTK Lampy w audio\";Jan Kowalski;1999;\nTESTK Zasilacze;Ewa Nowak;2005;\n;Bez tytułu;2000;\n");
        CHECK(csv.blad.empty() && csv.ksiazki.size() == 2 && csv.ostrzezenia.size() == 1);
        WynikImportuKsiazek w;
        CHECK(lk.importuj(csv.ksiazki, w) && w.dodano == 1 && w.pominieto == 1);
        CHECK(!KsiazkiCSV::parsuj("a;b\n1;2\n").blad.empty());   // brak kolumny Tytuł
        auto z = KsiazkiCSV::parsuj(KsiazkiCSV::naCSV(csv.ksiazki));
        CHECK(z.blad.empty() && z.ksiazki.size() == 2 && z.ksiazki[1].tytul == "TESTK Zasilacze" && z.ksiazki[1].rok == 2005);
        CHECK(KsiazkiCSV::parsuj(KsiazkiCSV::szablon()).ksiazki.size() == 2);
        // kolumna Wydanie: import, eksport i zapis w bazie
        auto cw = KsiazkiCSV::parsuj("Tytuł;Wydanie\nTESTK Z wydaniem;wydanie drugie\n");
        CHECK(cw.ksiazki.size() == 1 && cw.ksiazki[0].wydanie == "wydanie drugie");
        auto cw2 = KsiazkiCSV::parsuj(KsiazkiCSV::naCSV(cw.ksiazki));
        CHECK(cw2.ksiazki.size() == 1 && cw2.ksiazki[0].wydanie == "wydanie drugie");
        auto idw = lk.zapisz(cw.ksiazki[0]);
        CHECK(idw.has_value());
        if (idw) {
            auto zw = lk.pobierzKsiazke(*idw);
            CHECK(zw && zw->wydanie == "wydanie drugie");
            Ksiazka zm = *zw; zm.wydanie = "";
            CHECK(lk.zapisz(zm).has_value());
            auto zw2 = lk.pobierzKsiazke(*idw);
            CHECK(zw2 && zw2->wydanie.empty());
        }
        CHECK(KsiazkiCSV::parsuj(KsiazkiCSV::szablon()).ksiazki[0].wydanie == "wydanie czwarte");
    }

    // indeks treści i szukanie (bez pdftotext: strony podane wprost)
    CHECK(id && lk.zapiszIndeks(*id, {"Rozdział pierwszy. Lampa trioda i jej charakterystyki.", "", "Żarzenie lamp i zasilacz anodowy. Trioda ECC83."}));
    odczyt = lk.pobierzKsiazke(*id);
    CHECK(odczyt && odczyt->strony == 2 && !odczyt->zaindeksowano.empty());
    std::vector<TrafienieKsiazki> tr;
    CHECK(lk.szukajWTresci("TRIODA", 0, tr) && tr.size() == 2);
    CHECK(tr.size() == 2 && tr[0].tytul == "TESTK Lampy w audio" && tr[0].strona > 0 && tr[0].fragment.find("[trioda]") != std::string::npos);
    CHECK(lk.szukajWTresci("zarzenie ZASILACZ", 0, tr) && tr.size() == 1 && tr[0].strona == 3);   // polskie znaki i wielkość liter
    CHECK(lk.szukajWTresci("trioda zasilacz", *id, tr) && tr.size() == 1);
    CHECK(lk.szukajWTresci("trioda", *id + 100000, tr) && tr.empty());
    CHECK(lk.szukajWTresci("pentoda", 0, tr) && tr.empty());
    CHECK(lk.szukajWTresci("   ", 0, tr) && tr.empty());
    // ponowne indeksowanie zastępuje poprzedni indeks
    CHECK(lk.zapiszIndeks(*id, {"Tylko pentoda."}));
    CHECK(lk.szukajWTresci("trioda", 0, tr) && tr.empty());
    CHECK(lk.szukajWTresci("pentoda", 0, tr) && tr.size() == 1 && tr[0].strona == 1);
    CHECK(lk.usunIndeks(*id));
    CHECK(lk.szukajWTresci("pentoda", 0, tr) && tr.empty());
    odczyt = lk.pobierzKsiazke(*id);
    CHECK(odczyt && odczyt->strony == 0);

    // pożyczanie książek: jedna otwarta pożyczka naraz, zwrot, historia, przypomnienie o terminie
    CHECK(!lk.pozycz(*id, "", "", "", ""));
    CHECK(!lk.pozycz(*id, "Adam", "2024-05-10", "2024-05-01", ""));
    CHECK(lk.pozycz(*id, "Adam Kowalski", "2000-01-10", "2000-01-20", "okładka"));
    CHECK(!lk.pozycz(*id, "Ktoś inny", "", "", "") && lk.pobierzBlad().find("Adam Kowalski") != std::string::npos);
    odczyt = lk.pobierzKsiazke(*id);
    CHECK(odczyt && odczyt->pozyczonaPrzez == "Adam Kowalski");
    std::vector<Pozyczka> poz;
    CHECK(lk.przeterminowane(poz));
    bool jest = false;
    for (const Pozyczka& p : poz) if (p.idKsiazki == *id && p.osoba == "Adam Kowalski") jest = true;
    CHECK(jest);
    CHECK(lk.zwroc(*id, "2000-01-15"));
    CHECK(!lk.zwroc(*id));                       // nic nie jest pożyczone
    odczyt = lk.pobierzKsiazke(*id);
    CHECK(odczyt && odczyt->pozyczonaPrzez.empty());
    CHECK(lk.historia(*id, poz) && poz.size() == 1 && poz[0].zwrot == "2000-01-15" && poz[0].uwagi == "okładka");
    CHECK(lk.pozycz(*id, "Ewa", "", "", ""));

    // usunięcie książki usuwa jej indeks i historię pożyczek
    CHECK(lk.zapiszIndeks(*id, {"Tekst testowy"}));
    CHECK(lk.usun(*id));
    CHECK(lk.historia(*id, poz) && poz.empty());
    auto ile = m.pobierzPolaczenie()->zapytanie("SELECT count(*) FROM tbl_ksiazki_tresc WHERE id_ksiazki = $1::bigint", {std::to_string(*id)});
    CHECK(ile && ile->liczba(0, 0) == 0);
    sprzatanie();
}

static void testMetadanychKsiazek(const fs::path&) {
    std::cout << "== metadane książek (XMP, OPF)\n";
    using namespace MetadaneKsiazek;
    const std::string xmp =
        "<?xpacket begin='\xEF\xBB\xBF' id='W5M0MpCehiHzreSzNTczkc9d'?>"
        "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
        "<rdf:Description rdf:about=\"\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\" "
        "xmlns:prism=\"http://prismstandard.org/namespaces/basic/2.0/\" xmlns:pdf=\"http://ns.adobe.com/pdf/1.3/\" xmp:CreateDate=\"2019-04-02T10:11:12+02:00\">"
        "<dc:title><rdf:Alt><rdf:li xml:lang=\"en\">Other title</rdf:li><rdf:li xml:lang=\"x-default\">Sztuka  elektroniki</rdf:li></rdf:Alt></dc:title>"
        "<dc:creator><rdf:Seq><rdf:li>Paul Horowitz</rdf:li><rdf:li>Winfield Hill</rdf:li></rdf:Seq></dc:creator>"
        "<dc:publisher><rdf:Bag><rdf:li>WK&#321;</rdf:li></rdf:Bag></dc:publisher>"
        "<dc:subject><rdf:Bag><rdf:li>analog</rdf:li><rdf:li>wzmacniacze</rdf:li></rdf:Bag></dc:subject>"
        "<dc:language><rdf:Bag><rdf:li>pl-PL</rdf:li></rdf:Bag></dc:language>"
        "<dc:identifier>urn:isbn:978-83-206-1777-1</dc:identifier>"
        "<dc:description><rdf:Alt><rdf:li xml:lang=\"x-default\">Podr&#281;cznik</rdf:li></rdf:Alt></dc:description>"
        "</rdf:Description></rdf:RDF></x:xmpmeta><?xpacket end='w'?>";
    const std::string pdf = "%PDF-1.7\n binary \x01\x02 stream\n" + xmp + "\nendstream endobj\n%%EOF";
    CHECK(wytnijXMP(pdf).find("<x:xmpmeta") == 0 && wytnijXMP(pdf).find("</x:xmpmeta>") != std::string::npos);
    CHECK(wytnijXMP("%PDF-1.4 bez metadanych").empty());
    Dane d = zXMP(wytnijXMP(pdf));
    CHECK(d.tytul == "Sztuka elektroniki");                   // x-default, zwinięte białe znaki
    CHECK(d.autor == "Paul Horowitz, Winfield Hill");
    CHECK(d.wydawca == "WKŁ");
    CHECK(d.rok == 0);                                         // xmp:CreateDate to data utworzenia pliku, nie rok wydania
    CHECK(d.isbn == "978-83-206-1777-1");
    CHECK(d.jezyk == "polski");
    CHECK(d.tagi == "analog, wzmacniacze");
    CHECK(d.opis == "Podręcznik");
    CHECK(zXMP("to nie xml <").pusta());

    // tytuł śmieciowy z programu i słownik Info z pdfinfo uzupełniają braki
    const std::string xmp2 = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"r\"><rdf:Description xmlns:dc=\"d\">"
                             "<dc:title><rdf:Alt><rdf:li xml:lang=\"x-default\">Microsoft Word - skrypt.docx</rdf:li></rdf:Alt></dc:title>"
                             "<dc:creator><rdf:Seq><rdf:li>Jan Nowak</rdf:li></rdf:Seq></dc:creator></rdf:Description></rdf:RDF></x:xmpmeta>";
    Dane d2 = zXMP(xmp2);
    CHECK(d2.tytul.empty() && d2.autor == "Jan Nowak");
    Dane info = zInfoPDF("Title:           Lampy w audio\nAuthor:          Ktoś Inny\nKeywords:        lampy; zasilacze\nCreationDate:    Tue Mar  3 12:00:00 2015 CET\nPages: 12\n");
    CHECK(info.tytul == "Lampy w audio" && info.rok == 0 && info.tagi == "lampy, zasilacze");
    Dane razem = polacz(d2, info);
    CHECK(razem.tytul == "Lampy w audio" && razem.autor == "Jan Nowak" && razem.rok == 0);   // XMP ma pierwszeństwo
    CHECK(czyTytulSmieciowy("plik.pdf") && czyTytulSmieciowy("Untitled-1") && czyTytulSmieciowy("x") && !czyTytulSmieciowy("Lampy w audio"));
    CHECK(zInfoPDF("Title: Microsoft Word - a.doc\n").tytul.empty());
    CHECK(zInfoPDF("CreationDate:    D:20150302101112\n").rok == 0);   // data utworzenia pliku nie jest rokiem wydania
    CHECK(czyTytulSmieciowy("2015-09-18 15;30;23") && czyTytulSmieciowy("2015-09-18 15:30:23") && !czyTytulSmieciowy("1984"));
    CHECK(czyAutorSmieciowy("Test") && czyAutorSmieciowy("plus5volt") && czyAutorSmieciowy("Administrator") && !czyAutorSmieciowy("Paul Horowitz") && !czyAutorSmieciowy("Klimczewski, Czesław"));
    CHECK(czyOpisSmieciowy("Created PDF") && czyOpisSmieciowy("Generated by Foo") && !czyOpisSmieciowy("Podręcznik dla radioamatorów"));
    CHECK(zInfoPDF("Author: Test\nSubject: Created PDF\nTitle: 2015-09-18 15;30;23\n").autor.empty());
    CHECK(zInfoPDF("Author: Test\nSubject: Created PDF\nTitle: 2015-09-18 15;30;23\n").opis.empty());
    CHECK(zInfoPDF("Author: Test\nSubject: Created PDF\nTitle: 2015-09-18 15;30;23\n").tytul.empty());
    // rok i tytuł z nazwy pliku
    CHECK(LogikaKsiazek::rokZNazwyPliku("1964 ABC radioamatora.pdf") == 1964 && LogikaKsiazek::rokZNazwyPliku("1984.pdf") == 0 &&
          LogikaKsiazek::rokZNazwyPliku("Lampy w audio.pdf") == 0 && LogikaKsiazek::rokZNazwyPliku("12345 x.pdf") == 0);
    CHECK(LogikaKsiazek::tytulZNazwyPliku("1964 ABC radioamatora.pdf") == "ABC radioamatora");
    CHECK(LogikaKsiazek::tytulZNazwyPliku("1979 Z elektroakustyka za pan brat..pdf") == "Z elektroakustyka za pan brat");

    // EPUB (OPF)
    const std::string opf =
        "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\"><metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
        "xmlns:opf=\"http://www.idpf.org/2007/opf\"><dc:title>The Art of Electronics</dc:title><dc:creator opf:role=\"aut\">Paul Horowitz</dc:creator>"
        "<dc:creator opf:role=\"aut\">Winfield Hill</dc:creator><dc:publisher>Cambridge University Press</dc:publisher><dc:date>2015-04-09</dc:date>"
        "<dc:identifier id=\"uuid\">3f2504e0-4f89-11d3-9a0c-0305e82c3301</dc:identifier><dc:identifier opf:scheme=\"ISBN\">9780521809269</dc:identifier>"
        "<dc:language>en</dc:language><dc:subject>electronics</dc:subject><dc:subject>analog</dc:subject></metadata></package>";
    Dane e = zOPF(opf);
    CHECK(e.tytul == "The Art of Electronics" && e.autor == "Paul Horowitz, Winfield Hill" && e.wydawca == "Cambridge University Press");
    CHECK(e.rok == 2015 && e.isbn == "9780521809269" && e.jezyk == "angielski" && e.tagi == "electronics, analog");
    CHECK(nazwaJezyka("de") == "niemiecki" && nazwaJezyka("xx") == "xx" && nazwaJezyka("PL_pl") == "polski");
}

static void testNarzedzi(const fs::path&) {
    std::cout << "== narzędzia i pożyczki\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    CHECK(m.wersjaSchematu() >= 10);
    LogikaNarzedzi ln(m);
    auto sprzatanie = [&] { m.wykonaj("DELETE FROM tbl_narzedzia WHERE nazwa LIKE 'TESTN %'"); };
    sprzatanie();

    CHECK(LogikaNarzedzi::czyData("2024-02-29") && !LogikaNarzedzi::czyData("2023-02-29") && !LogikaNarzedzi::czyData("2023-13-01"));
    CHECK(!LogikaNarzedzi::czyData("2023-1-01") && !LogikaNarzedzi::czyData("") && !LogikaNarzedzi::czyData("abcd-ef-gh"));

    Narzedzie n; n.nazwa = "TESTN Lutownica"; n.producent = "Weller"; n.model = "WTCP"; n.kategoria = "Lutowanie"; n.cena = 450.5; n.dataZakupu = "2019-03-14";
    auto id = ln.zapisz(n);
    CHECK(id.has_value());
    auto o = ln.pobierzNarzedzie(id.value_or(0));
    CHECK(o && o->nazwa == n.nazwa && o->cena && *o->cena == 450.5 && o->dataZakupu == "2019-03-14" && !o->pozyczone);
    Narzedzie zle; CHECK(!ln.zapisz(zle));
    zle.nazwa = "TESTN zla data"; zle.dataZakupu = "14.03.2019"; CHECK(!ln.zapisz(zle));

    // pożyczka: jedna otwarta naraz, zwrot, historia
    CHECK(!ln.pozycz(*id, "", "", "", ""));                                  // brak osoby
    CHECK(!ln.pozycz(*id, "Adam", "2024-05-10", "2024-05-01", ""));          // termin przed datą pożyczenia
    CHECK(ln.pozycz(*id, "Adam Kowalski", "2000-01-10", "2000-01-20", "z grotem"));
    CHECK(!ln.pozycz(*id, "Ktoś inny", "", "", "") && ln.pobierzBlad().find("Adam Kowalski") != std::string::npos);
    o = ln.pobierzNarzedzie(*id);
    CHECK(o && o->pozyczone && o->pozyczonePrzez == "Adam Kowalski" && o->pozyczoneOd == "2000-01-10" && o->termin == "2000-01-20" && o->przeterminowane);

    std::vector<Narzedzie> lista;
    FiltrNarzedzi f; f.tekst = "TESTN";
    CHECK(ln.pobierz(f, lista) && lista.size() == 1);
    f.tekst = "kowalski";                                                    // szukanie po osobie, której pożyczono
    CHECK(ln.pobierz(f, lista) && lista.size() == 1);
    f.tekst = "TESTN"; f.tylkoPozyczone = true;
    CHECK(ln.pobierz(f, lista) && lista.size() == 1);
    f.tylkoPrzeterminowane = true;
    CHECK(ln.pobierz(f, lista) && lista.size() == 1);
    std::vector<Pozyczka> przet;
    CHECK(ln.przeterminowane(przet));
    bool jest = false;
    for (const Pozyczka& p : przet) if (p.idNarzedzia == *id) { jest = true; CHECK(p.przeterminowana && p.zwrot.empty()); }
    CHECK(jest);

    CHECK(ln.zwroc(*id, "2000-01-25"));
    CHECK(!ln.zwroc(*id) && !ln.pobierzBlad().empty());                      // nie jest pożyczone
    o = ln.pobierzNarzedzie(*id);
    CHECK(o && !o->pozyczone);
    f.tylkoPrzeterminowane = false;
    CHECK(ln.pobierz(f, lista) && lista.empty());                            // już nie pożyczone
    std::vector<Pozyczka> hist;
    CHECK(ln.historia(*id, hist) && hist.size() == 1 && hist[0].zwrot == "2000-01-25" && hist[0].uwagi == "z grotem" && !hist[0].przeterminowana);
    // druga pożyczka bez terminu nie jest przeterminowana
    CHECK(ln.pozycz(*id, "Ewa", "", "", ""));
    CHECK(ln.historia(*id, hist) && hist.size() == 2 && hist[0].osoba == "Ewa" && !hist[0].przeterminowana);
    CHECK(ln.zwroc(*id));
    auto osoby = ln.osoby();
    CHECK(osoby.size() >= 2);
    // zwrot nie może być przed datą pożyczenia
    CHECK(ln.pozycz(*id, "Jan", "2099-01-10", "", ""));
    CHECK(ln.zwroc(*id, "2099-01-05"));
    CHECK(ln.historia(*id, hist) && hist[0].osoba == "Jan" && hist[0].zwrot == "2099-01-10");

    // CSV i import
    {
        auto csv = NarzedziaCSV::parsuj("\xEF\xBB\xBFNazwa;Model;Cena;Data zakupu\nTESTN Lutownica;WTCP;;\nTESTN Multimetr;UT61E;230,50;2021-11-02\n;x;;\nTESTN Zly;;abc;\n");
        CHECK(csv.blad.empty() && csv.narzedzia.size() == 3 && csv.ostrzezenia.size() == 2);
        WynikImportuNarzedzi w;
        CHECK(ln.importuj(csv.narzedzia, w) && w.dodano == 2 && w.pominieto == 1);   // Lutownica WTCP już jest
        CHECK(!NarzedziaCSV::parsuj("a;b\n1;2\n").blad.empty());
        auto z = NarzedziaCSV::parsuj(NarzedziaCSV::naCSV(csv.narzedzia));
        CHECK(z.blad.empty() && z.narzedzia.size() == 3 && z.narzedzia[1].cena && *z.narzedzia[1].cena == 230.5);
        CHECK(NarzedziaCSV::parsuj(NarzedziaCSV::szablon()).narzedzia.size() == 2);
        WynikImportuNarzedzi w2;
        CHECK(ln.importuj(csv.narzedzia, w2) && w2.dodano == 0 && w2.pominieto == 3);
    }
    // usunięcie narzędzia usuwa historię
    CHECK(ln.usun(*id));
    CHECK(ln.historia(*id, hist) && hist.empty());
    sprzatanie();
}

static void testSerwisu(const fs::path&) {
    std::cout << "== ewidencja serwisowa\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    CHECK(m.wersjaSchematu() >= 18);
    LogikaSerwisu ls(m);
    auto sprzatanie = [&] {
        m.wykonaj("DELETE FROM tbl_serwis WHERE urzadzenie LIKE 'TESTS %'");
        m.wykonaj("DELETE FROM tbl_transakcje WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE symbol LIKE 'TESTS\\_%')");
        m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TESTS\\_%'");
    };
    sprzatanie();

    WpisSerwisowy w;
    CHECK(!ls.zapisz(w));                                  // brak nazwy
    w.urzadzenie = "TESTS Przełącznik";
    w.producent = "Cisco"; w.model = "C2960"; w.numerSeryjny = "FOC123"; w.lokalizacja = "Węzeł Kielce";
    w.data = "2026-02-30";
    CHECK(!ls.zapisz(w));                                  // zła data
    w.data = "2026-03-10";
    w.rodzaj = "kosmiczny";
    CHECK(!ls.zapisz(w));
    w.rodzaj = "wymiana"; w.status = "zakończone"; w.technik = "Adam"; w.czasMin = 90;
    w.usterka = "Brak zasilania portu"; w.wykonano = "Wymieniono zasilacz";
    CzescSerwisowa c; c.nazwa = "Zasilacz 150 W"; c.ilosc = 1; c.numerStary = "PS-001"; c.numerNowy = "PS-777";
    CzescSerwisowa c2; c2.nazwa = "Kabel zasilający"; c2.ilosc = 2;
    w.czesci = {c, c2};
    c2.ilosc = 0; WpisSerwisowy zly = w; zly.czesci = {c2};
    CHECK(!ls.zapisz(zly));                                // ilość części
    auto id = ls.zapisz(w);
    CHECK(id.has_value());
    if (!id) { sprzatanie(); return; }
    auto o = ls.pobierzWpis(*id);
    CHECK(o && o->urzadzenie == "TESTS Przełącznik" && o->data == "2026-03-10" && o->czasMin && *o->czasMin == 90);
    CHECK(o && o->czesci.size() == 2 && o->czesci[0].numerNowy == "PS-777" && o->czesci[1].ilosc == 2);

    // druga wizyta u tego samego urządzenia, w trakcie
    WpisSerwisowy w2; w2.urzadzenie = "TESTS Przełącznik"; w2.numerSeryjny = "FOC123"; w2.data = "2026-04-01"; w2.rodzaj = "przegląd"; w2.status = "w trakcie";
    auto id2 = ls.zapisz(w2);
    CHECK(id2.has_value());
    WpisSerwisowy w3; w3.urzadzenie = "TESTS Modem"; w3.data = "2025-12-01"; w3.status = "oczekuje na części";
    auto id3 = ls.zapisz(w3);
    CHECK(id3.has_value());

    std::vector<WpisSerwisowy> l;
    FiltrSerwisu f; f.tekst = "TESTS";
    CHECK(ls.pobierz(f, l) && l.size() == 3 && l[0].id == *id2 && l[2].id == *id3);      // najnowsze pierwsze
    CHECK(l[2].liczbaCzesci == 0);
    for (const auto& e : l) if (e.id == *id) CHECK(e.liczbaCzesci == 2);
    f.tekst = "PS-777";                                    // numer części
    CHECK(ls.pobierz(f, l) && l.size() == 1 && l[0].id == *id);
    f.tekst = "zasilacz";                                  // opis wykonanych czynności / nazwa części
    CHECK(ls.pobierz(f, l) && l.size() == 1);
    f = FiltrSerwisu(); f.tekst = "TESTS"; f.status = "w trakcie";
    CHECK(ls.pobierz(f, l) && l.size() == 1 && l[0].id == *id2);
    f = FiltrSerwisu(); f.tekst = "TESTS"; f.rodzaj = "wymiana";
    CHECK(ls.pobierz(f, l) && l.size() == 1 && l[0].id == *id);
    f = FiltrSerwisu(); f.tekst = "TESTS"; f.od = "2026-01-01"; f.doDaty = "2026-03-31";
    CHECK(ls.pobierz(f, l) && l.size() == 1 && l[0].id == *id);
    f.od = "zła data";
    CHECK(!ls.pobierz(f, l));

    std::vector<WpisSerwisowy> h;
    CHECK(ls.historiaUrzadzenia("foc123", "", h) && h.size() == 2);                 // po numerze seryjnym, bez wielkości liter
    CHECK(ls.historiaUrzadzenia("", "tests modem", h) && h.size() == 1);            // po nazwie, gdy brak numeru
    CHECK(!ls.historiaUrzadzenia("", "", h));

    // edycja: zamiana listy części
    o->czesci.pop_back(); o->wykonano = "Zmieniono"; o->status = "oczekuje na części";
    CHECK(ls.zapisz(*o).has_value());
    auto o2 = ls.pobierzWpis(*id);
    CHECK(o2 && o2->czesci.size() == 1 && o2->wykonano == "Zmieniono" && o2->status == "oczekuje na części");

    // zdjęcia
    CHECK(ls.dodajZdjecie(*id, "/tmp/a.jpg", "przed"));
    CHECK(ls.dodajZdjecie(*id, "/tmp/b.jpg"));
    CHECK(!ls.dodajZdjecie(999999999, "/tmp/c.jpg"));
    CHECK(!ls.dodajZdjecie(*id, "  "));
    o2 = ls.pobierzWpis(*id);
    CHECK(o2 && o2->zdjecia.size() == 2 && o2->zdjecia[0].opis == "przed");
    // edycja wpisu nie kasuje zdjęć
    CHECK(o2 && ls.zapisz(*o2).has_value());
    o2 = ls.pobierzWpis(*id);
    CHECK(o2 && o2->zdjecia.size() == 2);
    if (o2) CHECK(ls.usunZdjecie(o2->zdjecia[0].id));
    o2 = ls.pobierzWpis(*id);
    CHECK(o2 && o2->zdjecia.size() == 1);

    // podpowiedzi i eksport
    const auto u = ls.urzadzenia();
    CHECK(std::find(u.begin(), u.end(), "TESTS Modem") != u.end());
    const auto tt = ls.technicy();
    CHECK(std::find(tt.begin(), tt.end(), "Adam") != tt.end());
    WpisSerwisowy pelny = *ls.pobierzWpis(*id);
    const std::string csv = LogikaSerwisu::naCSV({pelny, *ls.pobierzWpis(*id3)});
    CHECK(csv.find("Zasilacz 150 W") != std::string::npos && csv.find("TESTS Modem") != std::string::npos);
    CHECK(std::count(csv.begin(), csv.end(), '\n') == 3);                           // nagłówek + 1 część + wpis bez części

    // części z magazynu: powiązanie, pobranie ze stanu, zwrot
    {
        LogikaMagazynu lm(m);
        Element el; el.symbol = "TESTS_EL"; el.iloscDostepna = 5;
        auto ide = lm.zapiszElement(el);
        CHECK(ide.has_value());
        if (ide) {
            WpisSerwisowy wm; wm.urzadzenie = "TESTS Magazyn"; wm.data = "2026-05-05";
            CzescSerwisowa cm; cm.nazwa = "TESTS_EL kondensator"; cm.ilosc = 2; cm.idElementu = *ide; cm.pobierz = true;
            wm.czesci = {cm};
            CzescSerwisowa za_duzo = cm; za_duzo.ilosc = 99;
            WpisSerwisowy wz = wm; wz.czesci = {za_duzo};
            CHECK(!ls.zapisz(wz));                                                   // brak towaru: nic nie zapisano
            CHECK(lm.pobierzElement(*ide)->iloscDostepna == 5);
            std::vector<WpisSerwisowy> lz; FiltrSerwisu fz; fz.tekst = "TESTS Magazyn";
            CHECK(ls.pobierz(fz, lz) && lz.empty());
            CzescSerwisowa ulamek = cm; ulamek.ilosc = 1.5;
            wz.czesci = {ulamek};
            CHECK(!ls.zapisz(wz));                                                   // sztuki z magazynu są całkowite
            auto idm = ls.zapisz(wm);
            CHECK(idm.has_value());
            CHECK(lm.pobierzElement(*ide)->iloscDostepna == 3);                      // pobrano 2 szt.
            auto om = idm ? ls.pobierzWpis(*idm) : std::nullopt;
            CHECK(om && om->czesci.size() == 1 && om->czesci[0].pobrano && om->czesci[0].idElementu == *ide && om->czesci[0].symbolElementu == "TESTS_EL");
            if (om) {
                CHECK(ls.zapisz(*om).has_value());                                   // ponowny zapis nie pobiera drugi raz
                CHECK(lm.pobierzElement(*ide)->iloscDostepna == 3);
                WpisSerwisowy bez = *om; bez.czesci.clear();
                CHECK(ls.zapisz(bez).has_value());                                   // usunięcie części bez zwrotu
                CHECK(lm.pobierzElement(*ide)->iloscDostepna == 3);
            }
            // zwrot przy usunięciu części i wpisu
            WpisSerwisowy w2m; w2m.urzadzenie = "TESTS Magazyn 2"; w2m.czesci = {cm};
            auto id2m = ls.zapisz(w2m);
            CHECK(id2m && lm.pobierzElement(*ide)->iloscDostepna == 1);
            auto o2m = ls.pobierzWpis(*id2m);
            if (o2m) {
                o2m->czesci.clear();
                CHECK(ls.zapisz(*o2m, true).has_value());
                CHECK(lm.pobierzElement(*ide)->iloscDostepna == 3);                  // zwrot usuniętej części
            }
            auto id3m = ls.zapisz(w2m);
            CHECK(id3m && lm.pobierzElement(*ide)->iloscDostepna == 1);
            CHECK(ls.czesciPobrane(*id3m).size() == 1);
            CHECK(ls.usun(*id3m, true));
            CHECK(lm.pobierzElement(*ide)->iloscDostepna == 3);                      // zwrot przy usunięciu wpisu
            CHECK(ls.usun(*idm, false));
        }
    }

    // usunięcie wpisu usuwa części i zdjęcia
    CHECK(ls.usun(*id));
    auto zl = m.zapytanie("SELECT (SELECT count(*) FROM tbl_serwis_czesci WHERE id_serwisu = " + std::to_string(*id) +
                          ") + (SELECT count(*) FROM tbl_serwis_zdjecia WHERE id_serwisu = " + std::to_string(*id) + ")");
    CHECK(zl && zl->liczba(0, 0) == 0);
    CHECK(!ls.pobierzWpis(*id).has_value());
    sprzatanie();
}

static void testNazwObiektow(const fs::path&) {
    std::cout << "== nazwy i opisy obiektów bazy\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    CHECK(m.wersjaSchematu() >= 13);
    PolaczenieBazy* pol = m.pobierzPolaczenie();
    CHECK(pol != nullptr);
    if (!pol) return;
    auto liczba = [&](const std::string& sql) {
        auto o = pol->zapytanie(sql);
        return o ? std::atoi(o->tekst(0, 0).c_str()) : -1;
    };
    // konwencja: tabele tbl_*, widoki wid_*, funkcje fn_*, triggery trg_*
    CHECK(liczba("SELECT count(*) FROM pg_class WHERE relnamespace = 'public'::regnamespace AND relkind = 'r' AND relname NOT LIKE 'tbl\\_%'") == 0);
    CHECK(liczba("SELECT count(*) FROM pg_class WHERE relnamespace = 'public'::regnamespace AND relkind = 'v' AND relname NOT LIKE 'wid\\_%'") == 0);
    CHECK(liczba("SELECT count(*) FROM pg_proc WHERE pronamespace = 'public'::regnamespace AND proname NOT LIKE 'fn\\_%' "
                 "AND NOT EXISTS (SELECT 1 FROM pg_depend d WHERE d.objid = pg_proc.oid AND d.deptype = 'e')") == 0);
    CHECK(liczba("SELECT count(*) FROM pg_trigger t JOIN pg_class c ON c.oid = t.tgrelid WHERE c.relnamespace = 'public'::regnamespace "
                 "AND NOT t.tgisinternal AND t.tgname NOT LIKE 'trg\\_%'") == 0);
    // stare nazwy zniknęły
    CHECK(liczba("SELECT count(*) FROM pg_class WHERE relnamespace = 'public'::regnamespace AND relname LIKE '%bom%' AND relname NOT LIKE '%pozycje%'") == 0);
    CHECK(liczba("SELECT count(*) FROM information_schema.columns WHERE table_schema = 'public' "
                 "AND column_name IN ('modyfikowano', 'data_modyfikacji', 'data_dodania', 'data_utworzenia', 'dodano_przez', 'tsv')") == 0);
    // każda tabela, widok i kolumna ma opis
    CHECK(liczba("SELECT count(*) FROM pg_class WHERE relnamespace = 'public'::regnamespace AND relkind IN ('r', 'v') AND obj_description(oid, 'pg_class') IS NULL") == 0);
    CHECK(liczba("SELECT count(*) FROM information_schema.columns c WHERE c.table_schema = 'public' AND c.table_name LIKE 'tbl\\_%' "
                 "AND col_description(('public.' || quote_ident(c.table_name))::regclass, c.ordinal_position::int) IS NULL") == 0);
    CHECK(liczba("SELECT count(*) FROM pg_proc WHERE pronamespace = 'public'::regnamespace AND proname LIKE 'fn\\_%' AND obj_description(oid, 'pg_proc') IS NULL") == 0);
    // automatyczne znaczniki czasu działają przez nową funkcję
    CHECK(m.wykonaj("INSERT INTO tbl_projekty (nazwa) VALUES ('TESTNAZ projekt')"));
    CHECK(m.wykonaj("UPDATE tbl_projekty SET zmieniono = '2000-01-01' WHERE nazwa = 'TESTNAZ projekt'"));
    CHECK(liczba("SELECT count(*) FROM tbl_projekty WHERE nazwa = 'TESTNAZ projekt' AND zmieniono > '2001-01-01'") == 1);
    m.wykonaj("DELETE FROM tbl_projekty WHERE nazwa = 'TESTNAZ projekt'");
}

static void testSlownikaParametrow(const fs::path&) {
    std::cout << "== slownik parametrow\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    LogikaSlownikaParametrow sl(m);
    std::vector<WpisSlownikaParametrow> w;
    CHECK(sl.pobierz("", w) && w.size() >= OpisyParametrow::wbudowane().size() - 5);
    // klucze zasiane w SQL zgadzają się z kluczami liczonymi w C++
    auto odp = m.zapytanie("SELECT symbol, klucz FROM tbl_slownik_parametrow");
    CHECK(odp.has_value());
    int zle = 0;
    for (int i = 0; odp && i < odp->liczbaWierszy(); ++i)
        if (OpisyParametrow::klucz(odp->tekst(i, "symbol")) != odp->tekst(i, "klucz")) ++zle;
    CHECK(zle == 0);
    m.wykonaj("DELETE FROM tbl_slownik_parametrow WHERE klucz LIKE 'testslow%'");
    WpisSlownikaParametrow e; e.symbol = "TestSlow_X"; e.opis = "Mój opis";
    auto id = sl.zapisz(e);
    CHECK(id.has_value());
    WpisSlownikaParametrow dup; dup.symbol = "testslow x"; dup.opis = "inny";
    CHECK(!sl.zapisz(dup).has_value() && !sl.pobierzBlad().empty());     // ten sam klucz
    WpisSlownikaParametrow pusty; pusty.symbol = "  "; pusty.opis = "a";
    CHECK(!sl.zapisz(pusty).has_value());
    CHECK(sl.wczytajDoPamieci());
    CHECK(OpisyParametrow::zeSlownika("TESTSLOW(X)") == "Mój opis");
    e.id = *id; e.opis = "Zmieniony";
    CHECK(sl.zapisz(e).has_value() && sl.wczytajDoPamieci() && OpisyParametrow::zeSlownika("testslow_x") == "Zmieniony");
    CHECK(sl.pobierz("zmieniony", w) && w.size() == 1);
    CHECK(sl.usun(*id) && sl.wczytajDoPamieci() && OpisyParametrow::zeSlownika("testslow_x").empty());
    // usunięcie wbudowanego wpisu i jego przywrócenie
    CHECK(m.wykonaj("DELETE FROM tbl_slownik_parametrow WHERE klucz = 'wamax'"));
    CHECK(sl.wczytajDoPamieci() && OpisyParametrow::zeSlownika("W_amax").empty());
    CHECK(sl.przywrocBrakujace() == 1);
    CHECK(sl.wczytajDoPamieci() && !OpisyParametrow::zeSlownika("W_amax").empty());
    CHECK(sl.przywrocBrakujace() == 0);
    OpisyParametrow::wyczyscZBazy();
}

static void testKatalogu(const fs::path&) {
    std::cout << "== katalog\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    LogikaMagazynu mag(m);
    LogikaKatalogu kat(m);
    auto sprzatanie = [&] {
        m.wykonaj("DELETE FROM tbl_transakcje WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE symbol LIKE 'TESTK\\_%')");
        m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TESTK\\_%'");
        m.wykonaj("DELETE FROM tbl_katalog WHERE symbol LIKE 'TESTK\\_%'");
    };
    sprzatanie();

    PozycjaKatalogu k;
    k.symbol = "TESTK_LM358"; k.producent = "TI"; k.opis = "Podwójny wzmacniacz"; k.obudowa = "DIP-8";
    k.rodzina = "Wzmacniacze operacyjne";
    k.parametry = {{"Napięcie zasilania", "3-32 V", "reczny"}, {"Pasmo", "1 MHz", "datasheet"}, {"Wartość", "LM358", "reczny"}};
    auto id = kat.zapisz(k);
    CHECK(id.has_value());
    if (!id) return;
    // ten sam symbol i producent (inne wielkości liter) jest duplikatem, inny producent nie
    PozycjaKatalogu d = k; d.symbol = "testk_lm358"; d.producent = "ti";
    CHECK(!kat.zapisz(d).has_value() && !kat.pobierzBlad().empty());
    d.producent = "ST";
    auto id2 = kat.zapisz(d);
    CHECK(id2.has_value() && *id2 != *id);

    auto z = kat.pobierzPozycje(*id);
    CHECK(z && z->symbol == "TESTK_LM358" && z->parametry.size() == 3 && z->parametry[1].zrodlo == "datasheet");
    CHECK(z && z->parametr("pasmo") && z->liczbaElementow == 0 && z->wMagazynie == 0);

    // powiązanie z magazynem po symbolu i po symbolu producenta
    Element e; e.symbol = "TESTK_LM358"; e.iloscDostepna = 7;
    Element e2; e2.symbol = "TESTK_INNY"; e2.symbolProducenta = "testk_lm358"; e2.iloscDostepna = 3;
    CHECK(mag.zapiszElement(e).has_value() && mag.zapiszElement(e2).has_value());
    z = kat.pobierzPozycje(*id);
    CHECK(z && z->liczbaElementow == 2 && z->wMagazynie == 10);
    auto dla = kat.dlaElementu(e);
    CHECK(dla && dla->symbol == "TESTK_LM358");
    FiltrKatalogu f; f.tylkoWMagazynie = true; f.tekst = "TESTK_LM";
    std::vector<PozycjaKatalogu> lista;
    CHECK(kat.pobierz(f, lista) && lista.size() == 2);       // oba wpisy (TI i ST) pasują do symbolu
    f.tylkoWMagazynie = false; f.tekst = "wzmacniacz"; f.rodzina = "wzmacniacze OPERACYJNE";
    CHECK(kat.pobierz(f, lista) && lista.size() == 2);
    f.rodzina = "inna";
    CHECK(kat.pobierz(f, lista) && lista.empty());
    CHECK(!kat.rodziny().empty());

    // parametry: bez nadpisywania i z nadpisywaniem
    CHECK(kat.dodajParametry(*id, {{"Pasmo", "2 MHz", "datasheet"}, {"Temperatura pracy", "0...70 °C", "datasheet"}}, false));
    z = kat.pobierzPozycje(*id);
    CHECK(z && z->parametry.size() == 4 && z->parametr("Pasmo")->wartosc == "1 MHz");
    CHECK(kat.dodajParametry(*id, {{"pasmo", "2 MHz", "datasheet"}}, true));
    z = kat.pobierzPozycje(*id);
    CHECK(z && z->parametry.size() == 4 && z->parametr("Pasmo")->wartosc == "2 MHz");
    // opis parametru (dymek): zapis, odczyt, nadpisanie pustym nie kasuje, niepustym zmienia
    CHECK(z && z->parametr("Pasmo")->opis.empty());
    CHECK(kat.dodajParametry(*id, {{"Pasmo", "2 MHz", "reczny", "Pasmo przy wzmocnieniu 1"}}, true));
    z = kat.pobierzPozycje(*id);
    CHECK(z && z->parametr("Pasmo")->opis == "Pasmo przy wzmocnieniu 1");
    CHECK(kat.dodajParametry(*id, {{"Pasmo", "3 MHz", "datasheet"}}, true));
    z = kat.pobierzPozycje(*id);
    CHECK(z && z->parametr("Pasmo")->wartosc == "3 MHz" && z->parametr("Pasmo")->opis == "Pasmo przy wzmocnieniu 1");
    z->parametry.push_back({"W_amax", "25 W", "reczny", "Moc anody"});
    CHECK(kat.zapisz(*z));
    z = kat.pobierzPozycje(*id);
    CHECK(z && z->parametr("W_amax") && z->parametr("W_amax")->opis == "Moc anody" && z->parametr("Pasmo")->opis == "Pasmo przy wzmocnieniu 1");

    // z katalogu do magazynu: element dostaje dane i parametry, drugi raz się nie da
    auto el = LogikaKatalogu::elementZKatalogu(*z);
    CHECK(el.symbol == "TESTK_LM358" && el.symbolProducenta == "TESTK_LM358" && el.producent == "TI" && el.wartosc == "LM358");
    CHECK(el.parametry.find("Napięcie zasilania: 3-32 V") != std::string::npos && el.parametry.find("Wartość") == std::string::npos);
    CHECK(!kat.dodajDoMagazynu(mag, *id, 5, {"K", "A1", ""}, std::nullopt).has_value());    // symbol już jest
    m.wykonaj("DELETE FROM tbl_transakcje WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE symbol LIKE 'TESTK\\_%')");
    m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TESTK\\_%'");
    auto ide = kat.dodajDoMagazynu(mag, *id, 5, {"TESTK K", "A1", "2"}, std::nullopt);
    CHECK(ide.has_value());
    auto nowy = ide ? mag.pobierzElement(*ide) : std::nullopt;
    CHECK(nowy && nowy->iloscDostepna == 5 && nowy->szuflada == "A1" && nowy->przegroda == "2" && nowy->obudowa == "DIP-8");

    // import CSV: dodanie, pominięcie, aktualizacja, błąd wiersza
    auto csv = KatalogCSV::parsuj(
        "Symbol;Producent;Opis;Napięcie wejściowe\n"
        "TESTK_NOWY;ABC;Nowy element;5 V\n"
        "TESTK_LM358;TI;Zmieniony opis;\n"
        ";;Bez symbolu;\n");
    CHECK(csv.pozycje.size() == 3);
    WynikImportuKatalogu w;
    CHECK(kat.importuj(csv.pozycje, TrybKatalogu::Pomin, w));
    CHECK(w.dodano == 1 && w.pominieto == 1 && w.bledy.size() == 1 && w.bledy[0].find("wiersz 4") == 0);
    z = kat.pobierzPozycje(*id);
    CHECK(z && z->opis == "Podwójny wzmacniacz");
    CHECK(kat.importuj(csv.pozycje, TrybKatalogu::Aktualizuj, w));
    CHECK(w.dodano == 0 && w.zaktualizowano == 2 && w.bledy.size() == 1);
    z = kat.pobierzPozycje(*id);
    CHECK(z && z->opis == "Zmieniony opis" && z->parametry.size() == 5);      // parametry zachowane

    // usunięcie pozycji katalogu nie rusza magazynu, a parametry znikają kaskadowo
    CHECK(kat.usun(*id) && !kat.pobierzPozycje(*id).has_value());
    auto par = m.zapytanie("SELECT count(*) FROM tbl_katalog_parametry WHERE id_katalogu = " + std::to_string(*id));
    CHECK(par && par->liczba(0, 0) == 0);
    CHECK(mag.znajdzPoSymbolu("TESTK_LM358").has_value());
    sprzatanie();
}


static void testZbiorczych(const fs::path&) {
    std::cout << "== operacje zbiorcze, numer inwentarzowy, warianty katalogu\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    CHECK(m.wersjaSchematu() >= 14);
    LogikaMagazynu mag(m);
    LogikaKatalogu kat(m);
    LogikaNarzedzi ln(m);
    LogikaKsiazek lk(m);
    auto sprzatanie = [&] {
        m.wykonaj("DELETE FROM tbl_transakcje WHERE id_elementu IN (SELECT id FROM tbl_elementy WHERE symbol LIKE 'TESTZ\\_%')");
        m.wykonaj("DELETE FROM tbl_elementy WHERE symbol LIKE 'TESTZ\\_%'");
        m.wykonaj("DELETE FROM tbl_katalog WHERE symbol LIKE 'TESTZ\\_%'");
        m.wykonaj("DELETE FROM tbl_narzedzia WHERE nazwa LIKE 'TESTZ %'");
        m.wykonaj("DELETE FROM tbl_ksiazki WHERE tytul LIKE 'TESTZ %'");
    };
    sprzatanie();

    // łączenie tagów
    CHECK(LogikaMagazynu::polaczTagi("a, b", "B; c") == "a, b, c");
    CHECK(LogikaMagazynu::polaczTagi("", "x") == "x");
    CHECK(LogikaMagazynu::polaczTagi("x", "") == "x");

    // magazyn: zmiana zbiorcza
    std::vector<long long> idki;
    for (int i = 1; i <= 3; ++i) {
        Element e; e.symbol = "TESTZ_" + std::to_string(i); e.iloscDostepna = i; e.tagi = "stare";
        auto id = mag.zapiszElement(e);
        CHECK(id.has_value());
        if (id) idki.push_back(*id);
    }
    CHECK(idki.size() == 3);
    ZmianyZbiorcze zm;
    CHECK(zm.pusta());
    zm.producent = "Vishay"; zm.iloscMinimalna = 4; zm.cena = std::optional<double>(0.5); zm.tagi = "nowe"; zm.tagiDopisz = true; zm.tolerancja = "1%";
    zm.ilosc = 10;
    int zmieniono = 0, bledyZ = 0;
    CHECK(mag.zmienZbiorczo(idki, zm, &zmieniono, &bledyZ) && zmieniono == 3 && bledyZ == 0);
    for (long long id : idki) {
        auto e = mag.pobierzElement(id);
        CHECK(e && e->producent == "Vishay" && e->iloscMinimalna == 4 && e->cena && *e->cena == 0.5 && e->tagi == "stare, nowe" &&
              e->tolerancja == "1%" && e->iloscDostepna == 10);
    }
    ZmianyZbiorcze zm2; zm2.tagi = "tylko"; zm2.cena = std::optional<double>();   // zastąp tagi, usuń cenę
    CHECK(mag.zmienZbiorczo(idki, zm2, &zmieniono, &bledyZ) && zmieniono == 3);
    {
        auto e = mag.pobierzElement(idki[0]);
        CHECK(e && e->tagi == "tylko" && !e->cena && e->producent == "Vishay");
    }
    CHECK(!mag.zmienZbiorczo(idki, ZmianyZbiorcze(), &zmieniono, &bledyZ));      // pusta zmiana jest błędem

    // narzędzia: numer inwentarzowy (zapis, wyszukiwanie, CSV)
    Narzedzie n; n.nazwa = "TESTZ Multimetr"; n.numerInwentarzowy = "INW-0042";
    auto idn = ln.zapisz(n);
    CHECK(idn.has_value());
    auto on = ln.pobierzNarzedzie(idn.value_or(0));
    CHECK(on && on->numerInwentarzowy == "INW-0042");
    std::vector<Narzedzie> ln_lista;
    FiltrNarzedzi f; f.tekst = "INW-0042";
    CHECK(ln.pobierz(f, ln_lista) && ln_lista.size() == 1);
    {
        auto csv = NarzedziaCSV::parsuj(NarzedziaCSV::naCSV(ln_lista));
        CHECK(csv.blad.empty() && csv.narzedzia.size() == 1 && csv.narzedzia[0].numerInwentarzowy == "INW-0042");
    }
    n.id = idn.value_or(0); n.numerInwentarzowy = "INW-0043";
    CHECK(ln.zapisz(n).has_value());
    on = ln.pobierzNarzedzie(n.id);
    CHECK(on && on->numerInwentarzowy == "INW-0043");

    // katalog: zdjęcie i warianty grup wzmocnienia (BC547 -> BC547A/B/C)
    PozycjaKatalogu k;
    k.symbol = "TESTZ_BC547"; k.producent = "ON"; k.zdjecie = "/tmp/bc547.jpg";
    k.parametry = {{"hFE", "A: 110-220; B: 200-450; C: 420-800", "reczny"}};
    auto idk = kat.zapisz(k);
    CHECK(idk.has_value());
    auto pk = kat.pobierzPozycje(idk.value_or(0));
    CHECK(pk && pk->zdjecie == "/tmp/bc547.jpg");
    // import w trybie aktualizacji nie kasuje zdjęcia
    {
        KatalogCSV::Pozycja pz; pz.nrWiersza = 2; pz.katalog.symbol = "TESTZ_BC547"; pz.katalog.producent = "ON"; pz.katalog.opis = "NPN";
        WynikImportuKatalogu w;
        CHECK(kat.importuj({pz}, TrybKatalogu::Aktualizuj, w) && w.zaktualizowano == 1);
        pk = kat.pobierzPozycje(*idk);
        CHECK(pk && pk->zdjecie == "/tmp/bc547.jpg" && pk->opis == "NPN");
    }
    Element eb; eb.symbol = "TESTZ_BC547B"; eb.iloscDostepna = 5;
    Element ec; ec.symbol = "TESTZ_BC547C"; ec.iloscDostepna = 2;
    CHECK(mag.zapiszElement(eb).has_value() && mag.zapiszElement(ec).has_value());
    auto dla = kat.dlaElementu(eb);
    CHECK(dla && dla->symbol == "TESTZ_BC547");
    pk = kat.pobierzPozycje(*idk);
    CHECK(pk && pk->liczbaElementow == 2 && pk->wMagazynie == 7);
    // własna pozycja katalogu dla wariantu ma pierwszeństwo
    PozycjaKatalogu kb; kb.symbol = "TESTZ_BC547B"; kb.producent = "ON";
    CHECK(kat.zapisz(kb).has_value());
    dla = kat.dlaElementu(eb);
    CHECK(dla && dla->symbol == "TESTZ_BC547B");
    {
        FiltrKatalogu fk; fk.tylkoWMagazynie = true; fk.tekst = "TESTZ_BC547";
        std::vector<PozycjaKatalogu> wyn;
        CHECK(kat.pobierz(fk, wyn) && wyn.size() >= 1);
    }

    // literatura: zmiana zbiorcza autora, wydawcy i tagów
    std::vector<long long> kid;
    for (int i = 1; i <= 2; ++i) {
        Ksiazka kk; kk.tytul = "TESTZ Ksiazka " + std::to_string(i); kk.autor = "Stary"; kk.tagi = "lampy"; kk.rok = 2000 + i;
        auto id = lk.zapisz(kk);
        CHECK(id.has_value());
        if (id) kid.push_back(*id);
    }
    ZmianyZbiorczeKsiazek zk;
    CHECK(zk.pusta());
    CHECK(!lk.zmienZbiorczo(kid, zk));
    zk.autor = "Nowy Autor"; zk.wydawca = "WKiL"; zk.tagi = "audio"; zk.tagiDopisz = true;
    CHECK(lk.zmienZbiorczo(kid, zk, &zmieniono, &bledyZ) && zmieniono == 2 && bledyZ == 0);
    for (long long id : kid) {
        auto o = lk.pobierzKsiazke(id);
        CHECK(o && o->autor == "Nowy Autor" && o->wydawca == "WKiL" && o->tagi == "lampy, audio" && o->rok > 2000);
    }
    zk = ZmianyZbiorczeKsiazek(); zk.tagi = "x"; zk.tagiDopisz = false;
    CHECK(lk.zmienZbiorczo(kid, zk));
    { auto o = lk.pobierzKsiazke(kid[0]); CHECK(o && o->tagi == "x" && o->autor == "Nowy Autor"); }

    sprzatanie();
}


static void testKopiiBazy(const fs::path& tmp) {
    std::cout << "== kopia i przywracanie bazy\n";
    ManagerBazyDanych& m = ManagerBazyDanych::pobierz();
    if (!m.czyPolaczony()) CHECK(m.polacz());
    CHECK(m.inicjalizujBaze());
    PolaczenieBazy* p = m.pobierzPolaczenie();
    CHECK(p != nullptr);
    if (!p) return;
    m.wykonaj("DELETE FROM tbl_serwis WHERE urzadzenie LIKE 'TESTK %'");
    CHECK(m.wykonaj("INSERT INTO tbl_serwis (urzadzenie, uwagi) VALUES ('TESTK Zażółć gęślą jaźń', E'tab\\tnowa\\nlinia \\\\ ukośnik')"));
    CHECK(m.wykonaj("INSERT INTO tbl_serwis_czesci (id_serwisu, nazwa, ilosc) SELECT id, 'TESTK część', 2.5 FROM tbl_serwis WHERE urzadzenie = 'TESTK Zażółć gęślą jaźń'"));
    auto liczba = [&](const std::string& sql) { auto r = m.zapytanie(sql); return r ? r->liczba(0, 0) : -1; };
    const long long wSerwisie = liczba("SELECT count(*) FROM tbl_serwis");
    const long long wCzesciach = liczba("SELECT count(*) FROM tbl_serwis_czesci");
    const long long wElementach = liczba("SELECT count(*) FROM tbl_elementy");
    const long long wKategoriach = liczba("SELECT count(*) FROM tbl_kategorie");
    const std::string plik = (tmp / "kopia_test.mmkopia").string();
    int wywolania = 0;
    WynikKopii k = KopiaBazy::utworz(*p, plik, "test", ManagerBazyDanych::WYMAGANA_WERSJA_SCHEMATU, [&](const std::string&, int, int) { ++wywolania; });
    if (!k.ok) std::cerr << "  kopia: " << k.blad << "\n";
    CHECK(k.ok && k.tabele >= 20 && k.wiersze > 0 && k.bajty > 0 && wywolania == k.tabele && fs::exists(plik) && !fs::exists(plik + ".tmp"));
    NaglowekKopii n;
    std::string blad;
    CHECK(KopiaBazy::sprawdz(plik, n, blad) && n.schemat == ManagerBazyDanych::WYMAGANA_WERSJA_SCHEMATU && n.program == "test" && n.tabele == k.tabele);
    CHECK(KopiaBazy::proponowanaNazwa("dm test", 0).find("Magmass-kopia-dm_test-") == 0);

    // zmiany po kopii: usunięcie, dopisanie, śmieci w numeracji
    CHECK(m.wykonaj("DELETE FROM tbl_serwis WHERE urzadzenie LIKE 'TESTK %'"));
    CHECK(m.wykonaj("INSERT INTO tbl_serwis (urzadzenie) VALUES ('TESTK po kopii')"));
    CHECK(m.wykonaj("DELETE FROM tbl_kategorie WHERE id IN (SELECT id FROM tbl_kategorie ORDER BY id DESC LIMIT 1)") || true);
    WynikKopii w = KopiaBazy::przywroc(*p, plik, ManagerBazyDanych::WYMAGANA_WERSJA_SCHEMATU);
    if (!w.ok) std::cerr << "  przywracanie: " << w.blad << "\n";
    CHECK(w.ok && w.tabele == k.tabele && w.wiersze == k.wiersze);
    CHECK(liczba("SELECT count(*) FROM tbl_serwis") == wSerwisie);
    CHECK(liczba("SELECT count(*) FROM tbl_serwis_czesci") == wCzesciach);
    CHECK(liczba("SELECT count(*) FROM tbl_elementy") == wElementach);
    CHECK(liczba("SELECT count(*) FROM tbl_kategorie") == wKategoriach);
    CHECK(liczba("SELECT count(*) FROM tbl_serwis WHERE urzadzenie = 'TESTK po kopii'") == 0);
    auto wiersz = m.zapytanie("SELECT urzadzenie, uwagi FROM tbl_serwis WHERE urzadzenie LIKE 'TESTK %'");
    CHECK(wiersz && wiersz->liczbaWierszy() == 1 && wiersz->tekst(0, 0) == "TESTK Zażółć gęślą jaźń" && wiersz->tekst(0, 1) == "tab\tnowa\nlinia \\ ukośnik");
    CHECK(liczba("SELECT count(*) FROM tbl_serwis_czesci c JOIN tbl_serwis s ON s.id = c.id_serwisu WHERE c.nazwa = 'TESTK część' AND c.ilosc = 2.5") == 1);
    // numeracja: nowy wpis dostaje identyfikator większy od wszystkich istniejących
    CHECK(m.wykonaj("INSERT INTO tbl_serwis (urzadzenie) VALUES ('TESTK nowy po przywróceniu')"));
    CHECK(liczba("SELECT count(*) FROM tbl_serwis WHERE urzadzenie = 'TESTK nowy po przywróceniu' AND id = (SELECT max(id) FROM tbl_serwis)") == 1);

    // uszkodzony plik: zmieniony bajt, ucięty plik, obcy plik, kopia z nowszej struktury
    std::string tresc;
    { std::ifstream f(plik, std::ios::binary); std::ostringstream ss; ss << f.rdbuf(); tresc = ss.str(); }
    const std::string zly = (tmp / "zly.mmkopia").string();
    auto zapisz = [&](const std::string& t) { std::ofstream f(zly, std::ios::binary | std::ios::trunc); f << t; };
    std::string zmieniony = tresc;
    zmieniony[zmieniony.size() / 2] ^= 0x01;
    zapisz(zmieniony);
    CHECK(!KopiaBazy::sprawdz(zly, n, blad));
    CHECK(!KopiaBazy::przywroc(*p, zly, ManagerBazyDanych::WYMAGANA_WERSJA_SCHEMATU).ok);
    zapisz(tresc.substr(0, tresc.size() - 30));
    CHECK(!KopiaBazy::sprawdz(zly, n, blad));
    zapisz("to nie jest kopia\n");
    CHECK(!KopiaBazy::sprawdz(zly, n, blad) && blad.find("nie jest plik kopii") != std::string::npos);
    CHECK(!KopiaBazy::przywroc(*p, plik, ManagerBazyDanych::WYMAGANA_WERSJA_SCHEMATU - 1).ok);
    CHECK(!KopiaBazy::przywroc(*p, (tmp / "nie_ma.mmkopia").string(), ManagerBazyDanych::WYMAGANA_WERSJA_SCHEMATU).ok);
    // po nieudanych próbach dane są nietknięte
    CHECK(liczba("SELECT count(*) FROM tbl_serwis WHERE urzadzenie = 'TESTK nowy po przywróceniu'") == 1);

    m.wykonaj("DELETE FROM tbl_serwis WHERE urzadzenie LIKE 'TESTK %'");
}

int main() {
    const fs::path tmp = fs::temp_directory_path() / "dm_test_tmp";
    fs::remove_all(tmp);
    fs::create_directories(tmp);

    testKonfiguracji(tmp);
    testBazy(tmp);
    testMagazynu(tmp);
    testProjektow(tmp);
    testRaportow(tmp);
    testSklepow(tmp);
    testPomocy(tmp);
    testMiejsc(tmp);
    testImportuElementow(tmp);
    testKatalogu(tmp);
    testSlownikaParametrow(tmp);
    testObudow(tmp);
    testKsiazek(tmp);
    testMetadanychKsiazek(tmp);
    testNarzedzi(tmp);
    testSerwisu(tmp);
    testKopiiBazy(tmp);
    testZbiorczych(tmp);
    testNazwObiektow(tmp);

    fs::remove_all(tmp);
    std::cout << sprawdzenia << " sprawdzeń, " << bledy << " błędów\n";
    return bledy == 0 ? 0 : 1;
}
