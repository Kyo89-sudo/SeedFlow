// SeedFlow - main window, adding torrents: .torrent files, magnet links, command-line arguments and the save folder.
#include "mw_internal.hpp"

namespace sf {

// ------------------------------------------------------------------ adding torrents
static void after_add(int id) {
    if (id <= 0) return;
    ++g.settings.stats.added;
    std::string hash = g.engine.hash_of(id);
    if (!hash.empty()) meta_for(hash);
}
int add_created_torrent(std::wstring const& torrent_file, std::wstring const& save_dir, std::string& error) {
    AddResult r;
    int id = g.engine.add_torrent_file(narrow(torrent_file), narrow(save_dir), false, error, &r, true);
    if (id > 0) {
        after_add(id);
        log_line(L"In seeding: " + fs::path(torrent_file).filename().wstring());
        persist();
        refresh_now();
    }
    return id;
}
void add_files(std::vector<std::wstring> const& files) {
    std::string folder = download_dir();
    bool paused = g.settings.start_paused;
    if (g.settings.ask_save_path) {
        // Summary for the save-path dialog: name and size of one torrent, or count and total.
        std::wstring summary;
        std::int64_t total = 0;
        int readable = 0;
        for (auto const& f : files) {
            std::string name, err; std::int64_t size = 0; int count = 0;
            if (Engine::peek_torrent(narrow(f), name, size, count, err)) {
                ++readable; total += size;
                if (files.size() == 1)
                    summary = widen(name) + L"\n" + fmt_bytes(size) + L" · " + std::to_wstring(count) + L" file";
            }
        }
        if (files.size() > 1) summary = std::to_wstring(files.size()) + L" torrent · " + fmt_bytes(total) + L" in totale";
        bool dont_ask = false;
        // nothing readable: skip the question, the add below reports why each file failed
        if (readable && !dlg_add_torrent(g.main, summary, folder, paused, dont_ask)) return;
        if (dont_ask) { g.settings.ask_save_path = false; log_line(L"Cartella di salvataggio: non verrà più chiesta (Preferenze › Generale per riattivare)."); }
        if (readable) remember_dir(folder);
    }
    std::error_code ec;
    fs::create_directories(fs::path(widen(folder)), ec);
    for (auto const& f : files) {
        std::string err;
        AddResult r;
        int id = g.engine.add_torrent_file(narrow(f), folder, paused, err, &r);
        if (id > 0) { after_add(id); log_line(L"Aggiunto: " + fs::path(f).filename().wstring()); }
        else log_line(L"Non aggiunto (" + fs::path(f).filename().wstring() + L"): " + widen(err));
        if (id <= 0 && files.size() == 1)   // a duplicate is only information, other failures are warnings
            MessageBoxW(g.main, widen(err).c_str(), L"SeedFlow", r == AddResult::Duplicate ? MB_ICONINFORMATION : MB_ICONWARNING);
    }
    persist();
    refresh_now();
}
// "Sposta in un'altra cartella": choose the folder, then either move the data there or
// only point the torrents at it (data already moved by hand, followed by a recheck).
void move_selected() {
    auto ids = selected_ids();
    if (ids.empty()) return;
    Row const* first = row_by_id(ids[0]);
    std::wstring folder = first ? widen(first->v.save_path) : widen(download_dir());
    if (!pick_folder(g.main, folder)) return;
    TASKDIALOG_BUTTON buttons[] = {
        {1001, L"Sposta i file nella nuova cartella\nSeedFlow copia i dati e poi li elimina dalla posizione attuale."},
        {1002, L"I file sono già nella nuova cartella\nAggiorna solo il percorso ed esegue una verifica dei dati."},
    };
    std::wstring const content = (ids.size() == 1 && first ? L"«" + widen(first->v.name) + L"»" : std::to_wstring(ids.size()) + L" torrent") +
                                 L"\nNuova cartella: " + folder;
    TASKDIALOGCONFIG tc{};
    tc.cbSize = sizeof(tc);
    tc.hwndParent = g.main;
    tc.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
    tc.pszWindowTitle = L"Sposta in un'altra cartella";
    tc.pszMainIcon = TD_INFORMATION_ICON;
    tc.pszMainInstruction = L"Come vuoi cambiare il percorso?";
    tc.pszContent = content.c_str();
    tc.cButtons = 2;
    tc.pButtons = buttons;
    tc.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    int choice = 0;
    // TaskDialogIndirect exists only in Common Controls 6 (enabled by the manifest): resolve it at
    // run time so binaries without that manifest (the regression test) still load.
    using TaskDialogFn = HRESULT(WINAPI*)(TASKDIALOGCONFIG const*, int*, int*, BOOL*);
    auto task_dialog = reinterpret_cast<TaskDialogFn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"comctl32.dll"), "TaskDialogIndirect")));
    if (!task_dialog || FAILED(task_dialog(&tc, &choice, nullptr, nullptr))) {
        int const r = MessageBoxW(g.main, (content + L"\n\nSì: sposta i file nella nuova cartella.\nNo: i file sono già lì, aggiorna solo il percorso e verifica.").c_str(),
                                  L"Sposta in un'altra cartella", MB_ICONQUESTION | MB_YESNOCANCEL);
        choice = r == IDYES ? 1001 : r == IDNO ? 1002 : 0;
    }
    if (choice != 1001 && choice != 1002) return;
    bool const move_files = choice == 1001;
    std::error_code ec;
    fs::create_directories(fs::path(folder), ec);
    for (int id : ids) {
        std::string err;
        if (!g.engine.move_storage(id, narrow(folder), move_files, err)) { log_line(L"Spostamento non avviato: " + widen(err)); continue; }
        if (!move_files) g.engine.recheck(id);
    }
    remember_dir(narrow(folder));
    log_line(move_files ? L"Spostamento dei file avviato verso " + folder : L"Percorso aggiornato a " + folder + L": verifica dei dati avviata.");
    persist();
    refresh_now();
}
void add_magnets(std::vector<std::string> const& magnets, std::string const& folder, bool paused) {
    std::error_code ec;
    fs::create_directories(fs::path(widen(folder)), ec);
    for (auto const& m : magnets) {
        std::string err;
        AddResult r;
        int id = g.engine.add_magnet(m, folder, paused, err, &r);
        if (id > 0) { after_add(id); log_line(L"Magnet aggiunto"); }
        else {
            log_line(L"Magnet non aggiunto: " + widen(err));
            if (magnets.size() == 1) MessageBoxW(g.main, widen(err).c_str(), L"SeedFlow", r == AddResult::Duplicate ? MB_ICONINFORMATION : MB_ICONWARNING);
        }
    }
    persist();
    refresh_now();
}
void handle_arguments(std::wstring const& text) {
    std::vector<std::wstring> files;
    std::vector<std::string> magnets;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(text.c_str(), &argc);
    for (int i = 0; argv && i < argc; ++i) {
        std::wstring a = argv[i];
        if (_wcsnicmp(a.c_str(), L"magnet:?", 8) == 0) magnets.push_back(narrow(a));
        else if (a.size() > 8 && _wcsicmp(a.c_str() + a.size() - 8, L".torrent") == 0) files.push_back(a);
    }
    if (argv) LocalFree(argv);
    if (!files.empty()) add_files(files);
    if (!magnets.empty()) add_magnets(magnets, download_dir(), g.settings.start_paused);
}
void open_torrent_dialog() {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return;
    COMDLG_FILTERSPEC spec[] = {{L"File torrent (*.torrent)", L"*.torrent"}, {L"Tutti i file", L"*.*"}};
    dlg->SetFileTypes(2, spec);
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM);
    dlg->SetTitle(L"Apri file .torrent");
    std::vector<std::wstring> files;
    if (SUCCEEDED(dlg->Show(g.main))) {
        IShellItemArray* items = nullptr;
        if (SUCCEEDED(dlg->GetResults(&items))) {
            DWORD n = 0;
            items->GetCount(&n);
            for (DWORD i = 0; i < n; ++i) {
                IShellItem* it = nullptr;
                if (SUCCEEDED(items->GetItemAt(i, &it))) {
                    PWSTR p = nullptr;
                    if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) { files.emplace_back(p); CoTaskMemFree(p); }
                    it->Release();
                }
            }
            items->Release();
        }
    }
    dlg->Release();
    if (!files.empty()) add_files(files);
}


} // namespace sf
