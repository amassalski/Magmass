#include "KodSerwisu.h"

#include <cctype>

namespace KodSerwisu {

const char* const PREFIKS = "MMS";

namespace {
std::string przytnij(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}
char duza(char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); }
}  // namespace

std::string tekstKodu(long long idWpisu) {
    if (idWpisu <= 0) return std::string();
    return std::string(PREFIKS) + std::to_string(idWpisu);
}

std::optional<long long> idZKodu(const std::string& tekst) {
    const std::string t = przytnij(tekst);
    const std::string pref = PREFIKS;
    if (t.size() <= pref.size() || t.size() > pref.size() + 12) return std::nullopt;
    for (size_t i = 0; i < pref.size(); ++i)
        if (duza(t[i]) != pref[i]) return std::nullopt;
    long long wartosc = 0;
    for (size_t i = pref.size(); i < t.size(); ++i) {
        if (t[i] < '0' || t[i] > '9') return std::nullopt;
        wartosc = wartosc * 10 + (t[i] - '0');
    }
    if (wartosc <= 0) return std::nullopt;
    return wartosc;
}

bool poczatekKodu(const std::string& tekst) {
    const std::string t = przytnij(tekst);
    const std::string pref = PREFIKS;
    if (t.empty() || t.size() > pref.size() + 12) return false;
    for (size_t i = 0; i < t.size(); ++i) {
        if (i < pref.size()) {
            if (duza(t[i]) != pref[i]) return false;
        } else if (t[i] < '0' || t[i] > '9') {
            return false;
        }
    }
    return true;
}

EtykietyZPL::Etykieta etykieta(long long idWpisu, const std::string& data, const std::string& urzadzenie,
                               const std::string& lokalizacja, const std::string& zgloszenie, int kopie) {
    EtykietyZPL::Etykieta e;
    e.symbol = data.empty() ? std::string("Serwis") : "Serwis " + data;
    e.drugaLinia = urzadzenie;
    e.miejsce = lokalizacja;
    e.opis = zgloszenie;
    e.kod = tekstKodu(idWpisu);
    e.typ = KodKreskowy::Typ::Code128;
    e.kopie = kopie < 1 ? 1 : kopie;
    return e;
}

} // namespace KodSerwisu
