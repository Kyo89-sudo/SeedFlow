// SeedFlow - dialogs (templates in res/SeedFlow.rc): control helpers, save folder, magnet,
// add torrent and transfer limits. The other dialogs are in dlg_*.cpp.
#include "dlg_internal.hpp"

namespace sf {

// ------------------------------------------------------------------ helpers
std::wstring get_text(HWND dlg, int id) {
    HWND c = GetDlgItem(dlg, id);
    int n = GetWindowTextLengthW(c);
    std::wstring s(static_cast<std::size_t>(n) + 1, L'\0');
    int copied = GetWindowTextW(c, s.data(), n + 1);
    s.resize(static_cast<std::size_t>(copied));
    return s;
}
void set_text(HWND dlg, int id, std::wstring const& s) { SetDlgItemTextW(dlg, id, s.c_str()); }
void set_int(HWND dlg, int id, long long v) { set_text(dlg, id, std::to_wstring(v)); }
bool get_int(HWND dlg, int id, long long lo, long long hi, long long& out, wchar_t const* what) {
    if (!parse_int(get_text(dlg, id), out) || out < lo || out > hi) {
        std::wstring msg = std::wstring(what) + L": inserisci un valore tra " + std::to_wstring(lo) + L" e " + std::to_wstring(hi) + L".";
        MessageBoxW(dlg, msg.c_str(), L"SeedFlow", MB_ICONWARNING);
        SetFocus(GetDlgItem(dlg, id));
        SendDlgItemMessageW(dlg, id, EM_SETSEL, 0, -1);
        return false;
    }
    return true;
}
void check(HWND dlg, int id, bool on) { CheckDlgButton(dlg, id, on ? BST_CHECKED : BST_UNCHECKED); }
bool checked(HWND dlg, int id) { return IsDlgButtonChecked(dlg, id) == BST_CHECKED; }
void combo_add(HWND dlg, int id, wchar_t const* text) { SendDlgItemMessageW(dlg, id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text)); }
void combo_sel(HWND dlg, int id, int index) { SendDlgItemMessageW(dlg, id, CB_SETCURSEL, static_cast<WPARAM>(index), 0); }
int combo_get(HWND dlg, int id) { return static_cast<int>(SendDlgItemMessageW(dlg, id, CB_GETCURSEL, 0, 0)); }
void set_mono(HWND dlg, int id) { SendDlgItemMessageW(dlg, id, WM_SETFONT, reinterpret_cast<WPARAM>(g.mono), TRUE); }

bool pick_folder(HWND owner, std::wstring& folder) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return false;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(L"Cartella di download");
    IShellItem* start = nullptr;
    if (!folder.empty() && SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&start)))) {
        dlg->SetFolder(start);
        start->Release();
    }
    bool ok = false;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) { folder = p; CoTaskMemFree(p); ok = true; }
            item->Release();
        }
    }
    dlg->Release();
    return ok;
}

// Normalizes "\n" to "\r\n" for multiline EDIT controls.
std::wstring crlf(std::wstring const& s) {
    std::wstring out;
    for (wchar_t c : s) { if (c == L'\n') out += L"\r\n"; else if (c != L'\r') out += c; }
    return out;
}

// ------------------------------------------------------------------ save folder (shared by the magnet and torrent dialogs)
void remember_dir(std::string const& folder) {
    if (folder.empty()) return;
    auto& dirs = g.settings.recent_dirs;
    std::wstring const wanted = widen(folder);
    dirs.erase(std::remove_if(dirs.begin(), dirs.end(), [&](std::string const& d) {
        return _wcsicmp(widen(d).c_str(), wanted.c_str()) == 0; }), dirs.end());
    dirs.insert(dirs.begin(), folder);
    if (dirs.size() > 8) dirs.resize(8);
}
// Destination combo: the proposed folder first, then the recent ones.
static void fill_folder_combo(HWND dlg, int id, std::string const& current) {
    std::vector<std::wstring> items{widen(current)};
    for (auto const& d : g.settings.recent_dirs) {
        std::wstring w = widen(d);
        bool dup = false;
        for (auto const& x : items) dup = dup || _wcsicmp(x.c_str(), w.c_str()) == 0;
        if (!dup) items.push_back(w);
    }
    for (auto const& w : items) combo_add(dlg, id, w.c_str());
    set_text(dlg, id, items.front());
}
// Reads the folder from the dialog; it must be absolute, and is created on request.
static bool take_folder(HWND dlg, int id, std::string& out) {
    std::wstring f = get_text(dlg, id);
    while (f.size() > 3 && (f.back() == L'\\' || f.back() == L'/')) f.pop_back();
    std::error_code ec;
    if (f.empty() || !fs::path(f).is_absolute()) {
        MessageBoxW(dlg, L"Indica un percorso completo (es. D:\\Download).", L"SeedFlow", MB_ICONWARNING);
        return false;
    }
    if (!fs::is_directory(fs::path(f), ec)) {
        if (MessageBoxW(dlg, (L"La cartella «" + f + L"» non esiste. Crearla?").c_str(), L"SeedFlow", MB_ICONQUESTION | MB_YESNO) != IDYES) return false;
        if (!fs::create_directories(fs::path(f), ec) && !fs::is_directory(fs::path(f), ec)) {
            MessageBoxW(dlg, L"Impossibile creare la cartella.", L"SeedFlow", MB_ICONWARNING);
            return false;
        }
    }
    out = narrow(f);
    return true;
}
// ------------------------------------------------------------------ magnet
struct MagnetCtx { std::vector<std::string>* magnets; std::string* folder; bool* paused; };
static INT_PTR CALLBACK magnet_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<MagnetCtx*>(GetWindowLongPtrW(dlg, DWLP_USER));
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        ctx = reinterpret_cast<MagnetCtx*>(lp);
        fill_folder_combo(dlg, IDC_FOLDER, *ctx->folder);
        check(dlg, IDC_PAUSED, *ctx->paused);
        std::wstring clip = clipboard_text(dlg);
        if (clip.find(L"magnet:?") != std::wstring::npos) set_text(dlg, IDC_EDIT, crlf(clip));
        SetFocus(GetDlgItem(dlg, IDC_EDIT));
        return FALSE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_BROWSE: { std::wstring f = get_text(dlg, IDC_FOLDER); if (pick_folder(dlg, f)) set_text(dlg, IDC_FOLDER, f); return TRUE; }
        case IDOK: {
            std::wstring text = get_text(dlg, IDC_EDIT), line;
            ctx->magnets->clear();
            auto take = [&]() {
                auto p = line.find(L"magnet:?");
                if (p != std::wstring::npos) {
                    std::wstring m = line.substr(p);
                    while (!m.empty() && iswspace(m.back())) m.pop_back();
                    ctx->magnets->push_back(narrow(m));
                }
                line.clear();
            };
            for (wchar_t c : text) { if (c == L'\n') take(); else if (c != L'\r') line += c; }
            take();
            if (ctx->magnets->empty()) { MessageBoxW(dlg, L"Nessun magnet link valido (deve iniziare con magnet:?).", L"SeedFlow", MB_ICONWARNING); return TRUE; }
            if (!take_folder(dlg, IDC_FOLDER, *ctx->folder)) return TRUE;
            *ctx->paused = checked(dlg, IDC_PAUSED);
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        case IDCANCEL: EndDialog(dlg, IDCANCEL); return TRUE;
        }
        break;
    }
    return FALSE;
}
// ------------------------------------------------------------------ add torrent (save path)
struct AddCtx { std::wstring summary; std::string* folder; bool* paused; bool* dont_ask; };
static INT_PTR CALLBACK add_torrent_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<AddCtx*>(GetWindowLongPtrW(dlg, DWLP_USER));
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        ctx = reinterpret_cast<AddCtx*>(lp);
        {   // first line: torrent name (ellipsis when too long), second: size and files
            auto const nl = ctx->summary.find(L'\n');
            set_text(dlg, IDC_A_INFO, ctx->summary.substr(0, nl));
            set_text(dlg, IDC_A_SIZE, nl == std::wstring::npos ? std::wstring() : ctx->summary.substr(nl + 1));
        }
        fill_folder_combo(dlg, IDC_A_FOLDER, *ctx->folder);
        check(dlg, IDC_PAUSED, *ctx->paused);
        check(dlg, IDC_A_NOASK, false);
        return TRUE;
    }
    case WM_COMMAND:
        if (!ctx) break;
        switch (LOWORD(wp)) {
        case IDC_BROWSE: { std::wstring f = get_text(dlg, IDC_A_FOLDER); if (pick_folder(dlg, f)) set_text(dlg, IDC_A_FOLDER, f); return TRUE; }
        case IDOK: {
            if (!take_folder(dlg, IDC_A_FOLDER, *ctx->folder)) return TRUE;
            *ctx->paused = checked(dlg, IDC_PAUSED);
            *ctx->dont_ask = checked(dlg, IDC_A_NOASK);
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        case IDCANCEL: EndDialog(dlg, IDCANCEL); return TRUE;
        }
        break;
    }
    return FALSE;
}
bool dlg_add_torrent(HWND owner, std::wstring const& summary, std::string& folder, bool& paused, bool& dont_ask) {
    AddCtx ctx{summary, &folder, &paused, &dont_ask};
    return DialogBoxParamW(g.inst, MAKEINTRESOURCEW(IDD_ADDTORRENT), owner, add_torrent_proc, reinterpret_cast<LPARAM>(&ctx)) == IDOK;
}

bool dlg_magnet(HWND owner, std::vector<std::string>& magnets, std::string& folder, bool& paused) {
    MagnetCtx ctx{&magnets, &folder, &paused};
    return DialogBoxParamW(g.inst, MAKEINTRESOURCEW(IDD_MAGNET), owner, magnet_proc, reinterpret_cast<LPARAM>(&ctx)) == IDOK;
}

// ------------------------------------------------------------------ transfers / ratio
void fill_ratio_actions(HWND dlg, int id, bool with_global) {
    if (with_global) combo_add(dlg, id, L"Usa l'azione globale");
    for (auto const* label : kRatioActionLabels) combo_add(dlg, id, label);
}
struct RatioCtx { std::vector<int> ids; };
static INT_PTR CALLBACK ratio_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<RatioCtx*>(GetWindowLongPtrW(dlg, DWLP_USER));
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        ctx = reinterpret_cast<RatioCtx*>(lp);
        Row const* r = row_by_id(ctx->ids[0]);
        auto const& m = meta_for(r ? r->v.hash : g.engine.hash_of(ctx->ids[0]));
        std::wstring info = ctx->ids.size() > 1 ? std::to_wstring(ctx->ids.size()) + L" torrent selezionati."
            : L"«" + widen(r ? r->v.name : "") + L"»\nRatio attuale: " + (r ? fmt_ratio(r->ratio) : L"—");
        set_text(dlg, IDC_R_CURRENT, info);
        CheckRadioButton(dlg, IDC_R_GLOBAL, IDC_R_CUSTOM, m.ratio_mode == RatioNone ? IDC_R_NONE : m.ratio_mode == RatioCustom ? IDC_R_CUSTOM : IDC_R_GLOBAL);
        set_text(dlg, IDC_RATIO, fmt_double(m.ratio_limit > 0 ? m.ratio_limit : 2.0, 2));
        fill_ratio_actions(dlg, IDC_RATIOACTION, true);
        combo_sel(dlg, IDC_RATIOACTION, m.ratio_action + 1);
        std::wstring global = g.settings.global_ratio > 0 ? L"Usa l'impostazione globale (" + fmt_double(g.settings.global_ratio, 2) + L")"
                                                         : L"Usa l'impostazione globale (disattivata)";
        set_text(dlg, IDC_R_GLOBAL, global);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDOK: {
            int mode = checked(dlg, IDC_R_NONE) ? RatioNone : checked(dlg, IDC_R_CUSTOM) ? RatioCustom : RatioGlobal;
            double limit = 0;
            if (mode == RatioCustom && (!parse_double(get_text(dlg, IDC_RATIO), limit) || limit <= 0 || limit > 10000)) {
                MessageBoxW(dlg, L"Inserisci un ratio maggiore di 0 (es. 10).", L"SeedFlow", MB_ICONWARNING); return TRUE;
            }
            int action = combo_get(dlg, IDC_RATIOACTION) - 1;
            if (action == ActRemoveDelete && MessageBoxW(dlg, L"Al raggiungimento del ratio il torrent verrà rimosso e i suoi FILE CANCELLATI. Confermi?",
                    L"SeedFlow", MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES) return TRUE;
            for (int id : ctx->ids) {
                std::string hash = g.engine.hash_of(id);
                if (hash.empty()) continue;
                auto& m = meta_for(hash);
                m.ratio_mode = mode;
                if (mode == RatioCustom) m.ratio_limit = limit;
                m.ratio_action = action;
                m.ratio_done = false;
            }
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        case IDCANCEL: EndDialog(dlg, IDCANCEL); return TRUE;
        }
        break;
    }
    return FALSE;
}
bool dlg_ratio(HWND owner, std::vector<int> const& ids) {
    RatioCtx ctx{ids};
    return DialogBoxParamW(g.inst, MAKEINTRESOURCEW(IDD_RATIO), owner, ratio_proc, reinterpret_cast<LPARAM>(&ctx)) == IDOK;
}

struct LimitsCtx { int* down; int* up; };
static INT_PTR CALLBACK limits_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<LimitsCtx*>(GetWindowLongPtrW(dlg, DWLP_USER));
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        ctx = reinterpret_cast<LimitsCtx*>(lp);
        set_int(dlg, IDC_DOWN, *ctx->down); set_int(dlg, IDC_UP, *ctx->up);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            long long d, u;
            if (!get_int(dlg, IDC_DOWN, 0, 2000000, d, L"Download") || !get_int(dlg, IDC_UP, 0, 2000000, u, L"Upload")) return TRUE;
            *ctx->down = static_cast<int>(d); *ctx->up = static_cast<int>(u);
            EndDialog(dlg, IDOK); return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) { EndDialog(dlg, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}
bool dlg_limits(HWND owner, int& down, int& up) {
    LimitsCtx ctx{&down, &up};
    return DialogBoxParamW(g.inst, MAKEINTRESOURCEW(IDD_LIMITS), owner, limits_proc, reinterpret_cast<LPARAM>(&ctx)) == IDOK;
}

static INT_PTR CALLBACK trackers_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        std::wstring clip = clipboard_text(dlg);
        if (clip.find(L"://") != std::wstring::npos && clip.find(L"announce") != std::wstring::npos) set_text(dlg, IDC_EDIT, crlf(clip));
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            *reinterpret_cast<std::wstring*>(GetWindowLongPtrW(dlg, DWLP_USER)) = get_text(dlg, IDC_EDIT);
            EndDialog(dlg, IDOK); return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) { EndDialog(dlg, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}
bool dlg_trackers(HWND owner, std::wstring& text) {
    return DialogBoxParamW(g.inst, MAKEINTRESOURCEW(IDD_TRACKERS), owner, trackers_proc, reinterpret_cast<LPARAM>(&text)) == IDOK && !text.empty();
}

} // namespace sf


