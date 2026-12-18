#include "DialogNaklejkiSerwisu.h"
#include "DialogZebra.h"
#include "RysowanieEtykiet.h"
#include "../Narzedzia/KodSerwisu.h"
#include "../Narzedzia/Tlumaczenia.h"

#include <wx/clipbrd.h>
#include <wx/filedlg.h>
#include <wx/image.h>
#include <wx/log.h>
#include <wx/sizer.h>

#include <algorithm>

DialogNaklejkiSerwisu::DialogNaklejkiSerwisu(wxWindow* parent, const WpisSerwisowy& wpis)
    : wxDialog(parent, wxID_ANY, TR("Naklejka serwisowa z kodem kreskowym"), wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      wpis_(wpis) {
    zebra_ = UstawieniaZebry::wczytaj();

    wxBoxSizer* glowny = new wxBoxSizer(wxVERTICAL);
    glowny->Add(new wxStaticText(this, wxID_ANY,
        TR("Kod na naklejce to polecenie: po zeskanowaniu czytnikiem program otwiera ten wpis serwisowy.")),
        0, wxALL, 10);

    wxBoxSizer* srodek = new wxBoxSizer(wxHORIZONTAL);

    wxFlexGridSizer* siatka = new wxFlexGridSizer(2, 6, 8);
    scKopie_ = new wxSpinCtrl(this, wxID_ANY, "1", wxDefaultPosition, wxSize(80, -1), wxSP_ARROW_KEYS, 1, 99, 1);
    scSzer_ = new wxSpinCtrlDouble(this, wxID_ANY, "", wxDefaultPosition, wxSize(90, -1), wxSP_ARROW_KEYS, 8, 200,
                                   zebra_.etykieta.szerMm, 1);
    scWys_ = new wxSpinCtrlDouble(this, wxID_ANY, "", wxDefaultPosition, wxSize(90, -1), wxSP_ARROW_KEYS, 5, 200,
                                  zebra_.etykieta.wysMm, 1);
    siatka->Add(new wxStaticText(this, wxID_ANY, TR("Kopie")), 0, wxALIGN_CENTER_VERTICAL);
    siatka->Add(scKopie_);
    siatka->Add(new wxStaticText(this, wxID_ANY, TR("Szerokość naklejki [mm]")), 0, wxALIGN_CENTER_VERTICAL);
    siatka->Add(scSzer_);
    siatka->Add(new wxStaticText(this, wxID_ANY, TR("Wysokość naklejki [mm]")), 0, wxALIGN_CENTER_VERTICAL);
    siatka->Add(scWys_);
    siatka->Add(new wxStaticText(this, wxID_ANY, TR("Kod")), 0, wxALIGN_CENTER_VERTICAL);
    siatka->Add(new wxStaticText(this, wxID_ANY, TekstKodu()), 0, wxALIGN_CENTER_VERTICAL);

    wxBoxSizer* lewa = new wxBoxSizer(wxVERTICAL);
    lewa->Add(siatka, 0, wxBOTTOM, 10);
    wxButton* bZebra = new wxButton(this, wxID_ANY, TR("Drukuj na Zebrze"));
    wxButton* bUst = new wxButton(this, wxID_ANY, TR("Ustawienia drukarki Zebra..."));
    wxButton* bPng = new wxButton(this, wxID_ANY, TR("Zapisz jako PNG..."));
    wxButton* bRhino = new wxButton(this, wxID_ANY, TR("Co wpisać w Rhino 4200..."));
    wxButton* bKopiuj = new wxButton(this, wxID_ANY, TR("Kopiuj tekst kodu"));
    for (wxButton* b : {bZebra, bUst, bPng, bRhino, bKopiuj}) lewa->Add(b, 0, wxEXPAND | wxBOTTOM, 4);
    srodek->Add(lewa, 0, wxLEFT | wxRIGHT, 10);

    podglad_ = new wxStaticBitmap(this, wxID_ANY, wxBitmap(10, 10));
    srodek->Add(podglad_, 1, wxEXPAND | wxRIGHT, 10);
    glowny->Add(srodek, 1, wxEXPAND);

    info_ = new wxStaticText(this, wxID_ANY, wxEmptyString);
    glowny->Add(info_, 0, wxALL, 10);
    glowny->Add(CreateStdDialogButtonSizer(wxCLOSE), 0, wxEXPAND | wxALL, 8);
    SetSizerAndFit(glowny);
    SetEscapeId(wxID_CLOSE);

    scKopie_->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&) { Odswiez(); });
    scSzer_->Bind(wxEVT_SPINCTRLDOUBLE, [this](wxSpinDoubleEvent&) { Odswiez(); });
    scWys_->Bind(wxEVT_SPINCTRLDOUBLE, [this](wxSpinDoubleEvent&) { Odswiez(); });
    bZebra->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { DrukujZebra(); });
    bUst->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { UstawieniaDrukarki(); });
    bPng->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ZapiszPNG(); });
    bRhino->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { PokazRhino(); });
    bKopiuj->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { KopiujKod(); });
    Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_CLOSE); }, wxID_CLOSE);

    Odswiez();
}

wxString DialogNaklejkiSerwisu::TekstKodu() const { return TekstZUTF8(KodSerwisu::tekstKodu(wpis_.id)); }

EtykietyZPL::Ustawienia DialogNaklejkiSerwisu::UstawieniaEtykiety() const {
    EtykietyZPL::Ustawienia u = zebra_.etykieta;
    u.szerMm = scSzer_ ? scSzer_->GetValue() : u.szerMm;
    u.wysMm = scWys_ ? scWys_->GetValue() : u.wysMm;
    return u;
}

EtykietyZPL::Etykieta DialogNaklejkiSerwisu::Etykieta() const {
    return KodSerwisu::etykieta(wpis_.id, wpis_.data, wpis_.urzadzenie, wpis_.lokalizacja, wpis_.zgloszenie,
                                scKopie_ ? scKopie_->GetValue() : 1);
}

std::string DialogNaklejkiSerwisu::PoleceniaZPL() const { return EtykietyZPL::zpl(Etykieta(), UstawieniaEtykiety()); }

void DialogNaklejkiSerwisu::Odswiez() {
    wxBitmap bmp = RenderujUkladZPL(EtykietyZPL::zbudujUklad(Etykieta(), UstawieniaEtykiety()));
    wxImage img = bmp.ConvertToImage();
    if (img.IsOk() && img.GetWidth() > 0 && img.GetHeight() > 0) {
        const double s = std::min(420.0 / img.GetWidth(), 300.0 / img.GetHeight());
        img = img.Scale(std::max(1, static_cast<int>(img.GetWidth() * s)), std::max(1, static_cast<int>(img.GetHeight() * s)),
                        wxIMAGE_QUALITY_BILINEAR);
        podglad_->SetBitmap(wxBitmap(img));
        podglad_->SetMinSize(wxSize(420, 300));
    }
    Layout();
}

void DialogNaklejkiSerwisu::DrukujZebra() {
    std::string blad;
    wxBusyCursor zajety;
    if (WysylkaZPL::wyslij(zebra_.wysylka, PoleceniaZPL(), &blad)) {
        info_->SetLabel(zebra_.wysylka.tryb == WysylkaZPL::Tryb::Plik ? TR("✓ Zapisano polecenia ZPL do pliku.")
                                                                       : TR("✓ Wysłano do drukarki."));
    } else {
        info_->SetLabel(TR("✗ ") + TekstZUTF8(blad));
        wxMessageBox(TekstZUTF8(blad), TR("Naklejka serwisowa"), wxOK | wxICON_ERROR, this);
    }
    Layout();
}

void DialogNaklejkiSerwisu::UstawieniaDrukarki() {
    DialogZebra dlg(this, zebra_);
    if (dlg.ShowModal() != wxID_OK) return;
    const bool uzywaj = zebra_.uzywaj;
    zebra_ = dlg.Ustawienia();
    zebra_.uzywaj = uzywaj;
    zebra_.zapisz();
    Odswiez();
}

void DialogNaklejkiSerwisu::ZapiszPNG() {
    wxFileDialog dlg(this, TR("Zapisz naklejkę jako PNG"), wxEmptyString,
                     wxString::Format("naklejka_serwis_%lld.png", wpis_.id), TR("Obrazy PNG (*.png)|*.png"),
                     wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
    if (dlg.ShowModal() != wxID_OK) return;
    const wxBitmap bmp = RenderujUkladZPL(EtykietyZPL::zbudujUklad(Etykieta(), UstawieniaEtykiety()));
    wxLogNull cisza;
    if (bmp.ConvertToImage().SaveFile(dlg.GetPath(), wxBITMAP_TYPE_PNG))
        info_->SetLabel(TR("✓ Zapisano obraz."));
    else
        wxMessageBox(TR("Nie udało się zapisać pliku."), TR("Naklejka serwisowa"), wxOK | wxICON_ERROR, this);
    Layout();
}

void DialogNaklejkiSerwisu::KopiujKod() {
    if (wxTheClipboard->Open()) {
        wxTheClipboard->SetData(new wxTextDataObject(TekstKodu()));
        wxTheClipboard->Close();
        info_->SetLabel(TR("✓ Skopiowano: ") + TekstKodu());
        Layout();
    }
}

void DialogNaklejkiSerwisu::PokazRhino() {
    wxString t;
    t += TR("DYMO Rhino 4200 nie łączy się z komputerem, więc naklejkę trzeba wpisać na jego klawiaturze:\n\n");
    t += TR("1. Wybierz kod kreskowy (klawisz kodów kreskowych), typ Code 128 (może być też Code 39).\n");
    t += TR("2. Wpisz tekst kodu: ") + TekstKodu() + TR(" (wielkimi literami, bez spacji).\n");
    t += TR("3. Pod albo obok kodu dopisz zwykły tekst, np. datę ") + TekstZUTF8(wpis_.data) + TR(" i nazwę urządzenia.\n\n");
    t += TR("Czytnik wpisze ten sam tekst jak klawiatura, a program otworzy wpis serwisowy nr ") +
         wxString::Format("%lld", wpis_.id) + TR(". Kod jest krótki, żeby zmieścił się na wąskiej taśmie.");
    wxMessageBox(t, TR("Naklejka na Rhino 4200"), wxOK | wxICON_INFORMATION, this);
}
