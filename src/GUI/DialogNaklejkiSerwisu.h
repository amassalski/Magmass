#ifndef DIALOGNAKLEJKISERWISU_H
#define DIALOGNAKLEJKISERWISU_H

#include "../Model/Serwis.h"
#include "../Narzedzia/UstawieniaZebry.h"

#include <wx/wx.h>
#include <wx/spinctrl.h>

/**
 * Naklejka serwisowa: data, urządzenie i kod kreskowy (Code 128, tekst "MMS<numer wpisu>"), którego zeskanowanie
 * otwiera wpis w ewidencji serwisowej. Druk na Zebrze (ZPL) według ustawień z okna etykiet, zapis do PNG
 * oraz podpowiedź, co wpisać w drukarce bez połączenia z komputerem (DYMO Rhino 4200).
 */
class DialogNaklejkiSerwisu : public wxDialog {
public:
    DialogNaklejkiSerwisu(wxWindow* parent, const WpisSerwisowy& wpis);

    /// Polecenia ZPL dla bieżących ustawień (do testów)
    std::string PoleceniaZPL() const;
    wxString TekstKodu() const;

private:
    WpisSerwisowy wpis_;
    UstawieniaZebry zebra_;
    wxSpinCtrl* scKopie_ = nullptr;
    wxSpinCtrlDouble* scSzer_ = nullptr;
    wxSpinCtrlDouble* scWys_ = nullptr;
    wxStaticBitmap* podglad_ = nullptr;
    wxStaticText* info_ = nullptr;

    EtykietyZPL::Etykieta Etykieta() const;
    EtykietyZPL::Ustawienia UstawieniaEtykiety() const;
    void Odswiez();
    void DrukujZebra();
    void ZapiszPNG();
    void UstawieniaDrukarki();
    void PokazRhino();
    void KopiujKod();
};

#endif // DIALOGNAKLEJKISERWISU_H
