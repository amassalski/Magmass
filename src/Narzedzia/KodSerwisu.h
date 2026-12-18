#ifndef KODSERWISU_H
#define KODSERWISU_H

#include "../Eksport/EtykietyZPL.h"

#include <optional>
#include <string>

/**
 * Kod kreskowy naklejki serwisowej. Zeskanowany czytnikiem (wpisuje tekst jak klawiatura) działa jak polecenie:
 * "MMS123" = otwórz wpis serwisowy nr 123. Kod jest krótki i zapisany zwykłymi znakami (Code 128), więc można go
 * też wpisać ręcznie w drukarce, która nie łączy się z komputerem (np. DYMO Rhino 4200: klawisz kodu kreskowego,
 * Code 128 albo Code 39 wielkimi literami).
 */
namespace KodSerwisu {

extern const char* const PREFIKS;   ///< "MMS"

/// "MMS" + numer wpisu; pusty dla numeru <= 0
std::string tekstKodu(long long idWpisu);

/// Numer wpisu z zeskanowanego tekstu: "MMS" (wielkość liter bez znaczenia) i 1 do 12 cyfr, spacje i znaki końca
/// linii z brzegów są pomijane. Inny tekst (zwykły symbol, kod EAN elementu) daje nullopt.
std::optional<long long> idZKodu(const std::string& tekst);

/// Czy tekst może być początkiem kodu serwisowego (do wykrywania skanowania w trakcie wpisywania)
bool poczatekKodu(const std::string& tekst);

/// Etykieta (do EtykietyZPL) z datą, urządzeniem, lokalizacją, zgłoszeniem i kodem Code 128.
/// @p data w postaci RRRR-MM-DD albo pusta.
EtykietyZPL::Etykieta etykieta(long long idWpisu, const std::string& data, const std::string& urzadzenie,
                               const std::string& lokalizacja, const std::string& zgloszenie, int kopie = 1);

} // namespace KodSerwisu

#endif // KODSERWISU_H
