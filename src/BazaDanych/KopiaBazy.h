#ifndef KOPIABAZY_H
#define KOPIABAZY_H

#include "PolaczenieBazy.h"

#include <ctime>
#include <functional>
#include <string>

/**
 * Kopia zapasowa bazy Magmass bez pg_dump: dane wszystkich tabel programu (tbl_*) są odczytywane przez libpq (COPY ... TO STDOUT)
 * i zapisywane do jednego pliku tekstowego .mmkopia. Przywracanie (COPY ... FROM STDIN) działa na tej samej zasadzie, więc
 * użytkownik nie potrzebuje narzędzi PostgreSQL ani znajomości pg_dump.
 *
 * Struktura bazy (tabele, funkcje, widoki) nie jest w pliku: tworzy ją i aktualizuje program (Baza danych → Utwórz / zaktualizuj
 * strukturę). Plik zawiera dane i stany sekwencji (numeracji).
 *
 * Format pliku (UTF-8, bajty danych bez zmian):
 *   MAGMASS-KOPIA 1
 *   program<TAB>wersja programu    baza<TAB>nazwa    data<TAB>RRRR-MM-DD GG:MM:SS    schemat<TAB>wersja struktury    tabele<TAB>liczba
 *   (pusty wiersz)
 *   T<TAB>tabela<TAB>kolumny po przecinku<TAB>liczba wierszy<TAB>liczba bajtów   + dane COPY + LF     (dla każdej tabeli)
 *   S<TAB>sekwencja<TAB>wartość                                                        (dla każdej użytej sekwencji)
 *   K<TAB>suma kontrolna FNV-1a 64 (szesnastkowo) wszystkiego, co jest przed tym wierszem
 */
struct WynikKopii {
    bool ok = false;
    std::string blad;     ///< komunikat (po polsku) gdy !ok
    std::string raport;   ///< podsumowanie / ostrzeżenia (po polsku)
    int tabele = 0;
    long long wiersze = 0;
    long long bajty = 0;  ///< rozmiar pliku
};

struct NaglowekKopii {
    int format = 0;
    std::string program, baza, data;
    int schemat = 0;
    int tabele = 0;
};

using PostepKopii = std::function<void(const std::string& tabela, int numer, int razem)>;

namespace KopiaBazy {

/// Ustawia numerację automatyczną (sekwencje id) tak, by następny numer był większy od największego id w tabeli.
/// Naprawia błąd „klucz (id)=(N) już istnieje” po wczytaniu danych z jawnymi numerami (import, przywrócenie, ręczne SQL).
/// Zwraca false i wypełnia blad, gdy się nie udało.
bool naprawNumeracje(PolaczenieBazy& polaczenie, std::string& blad);


/// Zapisz kopię do pliku (najpierw plik tymczasowy, potem zmiana nazwy). Spójny odczyt: jedna transakcja tylko do odczytu.
WynikKopii utworz(PolaczenieBazy& polaczenie, const std::string& sciezka, const std::string& wersjaProgramu,
                  int wersjaSchematu, const PostepKopii& postep = nullptr);

/// Zastąp dane w bazie danymi z kopii (w jednej transakcji: błąd = baza bez zmian). Baza musi mieć strukturę programu.
/// Kopia z nowszą strukturą niż maksSchemat jest odrzucana.
WynikKopii przywroc(PolaczenieBazy& polaczenie, const std::string& sciezka, int maksSchemat,
                    const PostepKopii& postep = nullptr);

/// Sprawdź plik (nagłówek i suma kontrolna) bez dotykania bazy.
bool sprawdz(const std::string& sciezka, NaglowekKopii& naglowek, std::string& blad);

/// Proponowana nazwa pliku: Magmass-kopia-<baza>-RRRR-MM-DD_GGMM.mmkopia
std::string proponowanaNazwa(const std::string& baza, std::time_t czas);

}  // namespace KopiaBazy

#endif
