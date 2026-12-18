#!/bin/bash
# Integracja Magmass z pulpitem Trinity (TDE): wpis w menu K, ikony, powiadomienie o zmianie menu.
#
#   narzedzia/instalator/tde.sh [--odinstaluj] [--prefiks KATALOG]
#
# Domyślnie instaluje dla bieżącego użytkownika w ~/.local (nie wymaga uprawnień administratora).
# Dla wszystkich użytkowników: sudo narzedzia/instalator/tde.sh --prefiks /opt/trinity   (albo /usr)
# Program Magmass musi być już zainstalowany (np. z pakietu .deb) albo dostępny jako polecenie `magmass`
# lub plik Magmass w katalogu głównym projektu / budowania. Skrypt NIE kopiuje programu.
#
# Magmass to program wxWidgets/GTK, więc pod TDE działa jak zwykła aplikacja GTK. Wygląd okien (kolory,
# czcionki) bierze z motywu GTK; w TDE ustawia się go pakietem tde-gtk-qt-engine (Centrum sterowania TDE /
# Wygląd i motywy / Styl GTK) albo wybierając motyw GTK ręcznie. Skrypt tego nie zmienia.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
PREFIKS="${HOME}/.local"
AKCJA=instaluj
while [ $# -gt 0 ]; do
    case "$1" in
        --odinstaluj) AKCJA=odinstaluj ;;
        --prefiks) shift; PREFIKS="${1:?brak katalogu po --prefiks}" ;;
        -h|--help) sed -n '2,13p' "$0"; exit 0 ;;
        *) echo "Nieznana opcja: $1" >&2; exit 1 ;;
    esac
    shift
done

APPS="$PREFIKS/share/applications"
IKONY="$PREFIKS/share/icons/hicolor"

odswiez() {
    # TDE trzyma bufor menu (ksycoca); stare narzędzie nazywa się kbuildsycoca
    for p in tdebuildsycoca kbuildsycoca; do
        command -v "$p" >/dev/null 2>&1 && { "$p" >/dev/null 2>&1 || true; break; }
    done
    command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$APPS" 2>/dev/null || true
    command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -t "$IKONY" 2>/dev/null || true
}

if [ "$AKCJA" = odinstaluj ]; then
    rm -f "$APPS/magmass.desktop"
    for r in 16 24 32 48 64 128 256; do rm -f "$IKONY/${r}x${r}/apps/magmass.png"; done
    odswiez
    echo "Usunięto wpis menu i ikony Magmass z $PREFIKS."
    exit 0
fi

# Polecenie uruchamiające program
EXEC="$(command -v magmass || true)"
if [ -z "$EXEC" ]; then
    for k in "$ROOT/build-deb/Magmass" "$ROOT/build/Magmass" "$ROOT/Magmass"; do
        [ -x "$k" ] && { EXEC="$k"; break; }
    done
fi
[ -n "$EXEC" ] || { echo "Nie znaleziono programu Magmass (polecenie magmass ani plik w katalogach budowania)." >&2; exit 1; }

install -d "$APPS"
# Wpis menu: ścieżkę do programu podstawiamy, żeby działał też program z katalogu budowania
sed "s|^Exec=.*|Exec=$EXEC|" "$ROOT/Magmass.desktop" > "$APPS/magmass.desktop"
for r in 16 24 32 48 64 128 256; do
    [ -f "$ROOT/assets/ikony/app_$r.png" ] && install -D -m 644 "$ROOT/assets/ikony/app_$r.png" "$IKONY/${r}x${r}/apps/magmass.png"
done
odswiez
echo "Zainstalowano wpis menu i ikony Magmass w $PREFIKS (program: $EXEC)."
echo "Jeśli wpisu nie widać w menu K, wyloguj się i zaloguj ponownie albo uruchom: tdebuildsycoca"
