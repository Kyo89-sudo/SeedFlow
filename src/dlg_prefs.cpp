// SeedFlow - dialogs: unified Preferences window (one page per section) and the performance page.
#include "dlg_internal.hpp"

namespace sf {

// ------------------------------------------------------------------ performance
static void perf_fill(HWND dlg, std::map<std::string, int> const& values) {
    auto const& fields = tuning::memory_fields();
    for (std::size_t i = 0; i < fields.size() && i < 10; ++i) {
        auto const& f = fields[i];
        int v = 0;
        auto it = values.find(f.name);
        if (it != values.end()) v = it->second;
        else g.engine.get_int(f.name, true, v);
        set_int(dlg, IDC_FIELD0 + static_cast<int>(i), (v + f.scale / 2) / f.scale);
    }
}
static void perf_meminfo(HWND dlg) {
    auto m = memory_usage();
    auto c = g.engine.counters();
    std::wstring t = L"RAM: " + fmt_bytes(static_cast<std::int64_t>(m.working_set)) + L" · privata " +
        fmt_bytes(static_cast<std::int64_t>(m.private_bytes)) + L" · picco " + fmt_bytes(static_cast<std::int64_t>(m.peak_working_set)) +
        L".\nCache: " + fmt_bytes(c.disk_blocks_in_use * 16384) + L" · scrittura " + fmt_bytes(c.cached_blocks * 16384) +
        L" · I/O " + widen(g.engine.disk_io_name()) + L".";
    set_text(dlg, IDC_MEMINFO, t);
}
// ------------------------------------------------------------------ preferences
// Unified dialog (uTorrent style): tree on the left, one child page per section.
// Every page is created at start; OK / Applica asks each page to validate and store
// its values (WM_PAGE_APPLY), stopping at the first page that refuses.
constexpr UINT WM_PAGE_APPLY = WM_APP + 60;     // page -> DWLP_MSGRESULT TRUE if stored
static bool pref_autostart = false;             // applied to the registry only when every page is valid
static INT_PTR page_result(HWND dlg, bool ok) { SetWindowLongPtrW(dlg, DWLP_MSGRESULT, ok ? TRUE : FALSE); return TRUE; }

static INT_PTR CALLBACK pg_general(HWND dlg, UINT msg, WPARAM wp, LPARAM) {
    auto& s = g.settings;
    switch (msg) {
    case WM_INITDIALOG:
        check(dlg, IDC_CLOSETRAY, s.close_to_tray); check(dlg, IDC_MINTRAY, s.minimize_to_tray);
        check(dlg, IDC_CONFIRMREMOVE, s.confirm_remove); check(dlg, IDC_STARTPAUSED, s.start_paused);
        check(dlg, IDC_ASKPATH, s.ask_save_path);
        check(dlg, IDC_PEERFLAGS, s.show_peer_flags);
        set_text(dlg, IDC_GEOIPDIR, widen(s.geoip_dir));
        for (int i = 0; i < 6; ++i) check(dlg, IDC_SB_NET + i, (s.status_panes >> i) & 1);
        check(dlg, IDC_AUTOSTART, autostart_enabled()); check(dlg, IDC_STARTMIN, s.start_minimized);
        EnableWindow(GetDlgItem(dlg, IDC_STARTMIN), checked(dlg, IDC_AUTOSTART));
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_AUTOSTART) EnableWindow(GetDlgItem(dlg, IDC_STARTMIN), checked(dlg, IDC_AUTOSTART));
        if (LOWORD(wp) == IDC_GEOIPBROWSE) {
            std::wstring folder = get_text(dlg, IDC_GEOIPDIR);
            if (pick_folder(dlg, folder)) set_text(dlg, IDC_GEOIPDIR, folder);
            return TRUE;
        }
        break;
    case WM_PAGE_APPLY: {
        s.close_to_tray = checked(dlg, IDC_CLOSETRAY); s.minimize_to_tray = checked(dlg, IDC_MINTRAY);
        s.confirm_remove = checked(dlg, IDC_CONFIRMREMOVE); s.start_paused = checked(dlg, IDC_STARTPAUSED);
        s.ask_save_path = checked(dlg, IDC_ASKPATH);
        s.show_peer_flags = checked(dlg, IDC_PEERFLAGS);
        s.geoip_dir = narrow(get_text(dlg, IDC_GEOIPDIR));
        if (s.geoip_dir.size() > 4096) {
            MessageBoxW(dlg, L"Percorso del database GeoIP troppo lungo.", L"SeedFlow", MB_ICONWARNING);
            return page_result(dlg, false);
        }
        s.status_panes = 0;
        for (int i = 0; i < 6; ++i) if (checked(dlg, IDC_SB_NET + i)) s.status_panes |= 1 << i;
        s.start_minimized = checked(dlg, IDC_STARTMIN);
        pref_autostart = checked(dlg, IDC_AUTOSTART);
        return page_result(dlg, true);
    }
    }
    return FALSE;
}

static INT_PTR CALLBACK pg_folders(HWND dlg, UINT msg, WPARAM wp, LPARAM) {
    auto& s = g.settings;
    switch (msg) {
    case WM_INITDIALOG:
        set_text(dlg, IDC_FOLDER, widen(download_dir()));
        check(dlg, IDC_PREALLOC, s.preallocate);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_BROWSE) {
            std::wstring f = get_text(dlg, IDC_FOLDER);
            if (pick_folder(dlg, f)) set_text(dlg, IDC_FOLDER, f);
            return TRUE;
        }
        break;
    case WM_PAGE_APPLY: {
        std::wstring f = get_text(dlg, IDC_FOLDER);
        std::error_code ec;
        if (f.empty() || !fs::path(f).is_absolute()) {
            MessageBoxW(dlg, L"Cartella di download: indica un percorso completo (es. D:\\Download).", L"SeedFlow", MB_ICONWARNING);
            return page_result(dlg, false);
        }
        if (!fs::is_directory(fs::path(f), ec)) {
            if (MessageBoxW(dlg, (L"La cartella «" + f + L"» non esiste. Crearla?").c_str(), L"SeedFlow", MB_ICONQUESTION | MB_YESNO) != IDYES
                || !fs::create_directories(fs::path(f), ec)) return page_result(dlg, false);
        }
        if (narrow(f) != s.download_dir) log_line(L"Cartella di download: " + f);
        s.download_dir = narrow(f);
        s.preallocate = checked(dlg, IDC_PREALLOC);
        return page_result(dlg, true);
    }
    }
    return FALSE;
}

static INT_PTR CALLBACK pg_connection(HWND dlg, UINT msg, WPARAM wp, LPARAM) {
    auto& s = g.settings;
    switch (msg) {
    case WM_INITDIALOG:
        set_int(dlg, IDC_PORT, s.port);
        check(dlg, IDC_UPNP, s.upnp); check(dlg, IDC_NATPMP, s.natpmp); check(dlg, IDC_AUTOCHECK, s.auto_port_check);
        check(dlg, IDC_RANDOMSTART, s.random_port_start);
        check(dlg, IDC_IPV6, s.ipv6);
        combo_add(dlg, IDC_ENCRYPTION, L"Consentita (accetta anche connessioni in chiaro)");
        combo_add(dlg, IDC_ENCRYPTION, L"Preferita (cifra quando il peer lo supporta)");
        combo_add(dlg, IDC_ENCRYPTION, L"Richiesta (solo connessioni cifrate)");
        combo_sel(dlg, IDC_ENCRYPTION, std::clamp(s.encryption, 0, 2));
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_RANDOMPORT) {
            long long current = 0;
            parse_int(get_text(dlg, IDC_PORT), current);
            set_int(dlg, IDC_PORT, random_listen_port(static_cast<int>(current)));
            return TRUE;
        }
        break;
    case WM_PAGE_APPLY: {
        long long port;
        if (!get_int(dlg, IDC_PORT, 1024, 65535, port, L"Porta")) return page_result(dlg, false);
        s.port = static_cast<int>(port);
        s.upnp = checked(dlg, IDC_UPNP); s.natpmp = checked(dlg, IDC_NATPMP); s.auto_port_check = checked(dlg, IDC_AUTOCHECK);
        s.random_port_start = checked(dlg, IDC_RANDOMSTART);
        s.ipv6 = checked(dlg, IDC_IPV6);
        s.encryption = std::max(0, combo_get(dlg, IDC_ENCRYPTION));
        return page_result(dlg, true);
    }
    }
    return FALSE;
}

static INT_PTR CALLBACK pg_bandwidth(HWND dlg, UINT msg, WPARAM, LPARAM) {
    auto& s = g.settings;
    switch (msg) {
    case WM_INITDIALOG:
        set_int(dlg, IDC_DOWN, s.down_kib); set_int(dlg, IDC_UP, s.up_kib);
        set_int(dlg, IDC_CONNECTIONS, s.connections); set_int(dlg, IDC_SLOTS, s.upload_slots);
        return TRUE;
    case WM_PAGE_APPLY: {
        long long down, up, conn, slots;
        if (!get_int(dlg, IDC_DOWN, 0, 2000000, down, L"Download") || !get_int(dlg, IDC_UP, 0, 2000000, up, L"Upload") ||
            !get_int(dlg, IDC_CONNECTIONS, 10, 20000, conn, L"Connessioni") || !get_int(dlg, IDC_SLOTS, -1, 2000, slots, L"Slot upload"))
            return page_result(dlg, false);
        if (slots == 0) { MessageBoxW(dlg, L"Slot upload: usa -1 per illimitati oppure un valore positivo.", L"SeedFlow", MB_ICONWARNING); return page_result(dlg, false); }
        s.down_kib = static_cast<int>(down); s.up_kib = static_cast<int>(up);
        s.connections = static_cast<int>(conn); s.upload_slots = static_cast<int>(slots);
        return page_result(dlg, true);
    }
    }
    return FALSE;
}

static INT_PTR CALLBACK pg_bittorrent(HWND dlg, UINT msg, WPARAM, LPARAM) {
    auto& s = g.settings;
    switch (msg) {
    case WM_INITDIALOG:
        check(dlg, IDC_DHT, s.dht); check(dlg, IDC_PEX, s.pex); check(dlg, IDC_LSD, s.lsd);
        check(dlg, IDC_ALLTRACKERS, s.announce_all_trackers); check(dlg, IDC_ALLTIERS, s.announce_all_tiers);
        return TRUE;
    case WM_PAGE_APPLY:
        if (checked(dlg, IDC_PEX) != s.pex) MessageBoxW(dlg, L"La modifica del PeX sarà applicata al prossimo avvio di SeedFlow.", L"SeedFlow", MB_ICONINFORMATION);
        s.dht = checked(dlg, IDC_DHT); s.pex = checked(dlg, IDC_PEX); s.lsd = checked(dlg, IDC_LSD);
        s.announce_all_trackers = checked(dlg, IDC_ALLTRACKERS); s.announce_all_tiers = checked(dlg, IDC_ALLTIERS);
        return page_result(dlg, true);
    }
    return FALSE;
}

static INT_PTR CALLBACK pg_queue(HWND dlg, UINT msg, WPARAM, LPARAM) {
    auto& s = g.settings;
    switch (msg) {
    case WM_INITDIALOG:
        set_int(dlg, IDC_ACTIVEDL, s.active_downloads); set_int(dlg, IDC_ACTIVESEED, s.active_seeds);
        check(dlg, IDC_RATIOON, s.global_ratio > 0);
        set_text(dlg, IDC_RATIO, fmt_double(s.global_ratio > 0 ? s.global_ratio : 2.0, 2));
        fill_ratio_actions(dlg, IDC_RATIOACTION, false);
        combo_sel(dlg, IDC_RATIOACTION, std::clamp(s.global_ratio_action, 0, 3));
        return TRUE;
    case WM_PAGE_APPLY: {
        long long adl, aseed;
        if (!get_int(dlg, IDC_ACTIVEDL, 1, 1000, adl, L"Download attivi") || !get_int(dlg, IDC_ACTIVESEED, 1, 1000, aseed, L"Seed attivi"))
            return page_result(dlg, false);
        double ratio = 0;
        bool on = checked(dlg, IDC_RATIOON);
        if (on && (!parse_double(get_text(dlg, IDC_RATIO), ratio) || ratio <= 0 || ratio > 10000)) {
            MessageBoxW(dlg, L"Ratio: inserisci un numero maggiore di 0 (es. 2 oppure 10).", L"SeedFlow", MB_ICONWARNING);
            return page_result(dlg, false);
        }
        int action = std::max(0, combo_get(dlg, IDC_RATIOACTION));
        double new_ratio = on ? ratio : 0;
        bool changed = std::fabs(new_ratio - s.global_ratio) > 1e-9 || action != s.global_ratio_action;
        if (changed && on && action == ActRemoveDelete &&
            MessageBoxW(dlg, L"Al raggiungimento del ratio i torrent verranno rimossi e i loro FILE CANCELLATI dal disco. Confermi?",
                L"SeedFlow", MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES) return page_result(dlg, false);
        if (changed) for (auto& [hash, m] : s.torrents) if (m.ratio_mode == RatioGlobal) m.ratio_done = false; // new limit: re-arm
        s.active_downloads = static_cast<int>(adl); s.active_seeds = static_cast<int>(aseed);
        s.global_ratio = new_ratio;
        s.global_ratio_action = action;
        return page_result(dlg, true);
    }
    }
    return FALSE;
}

// Privacy: SeedFlow always presents itself as SeedFlow; only the handshake name and
// libtorrent's anonymous mode can be changed.
static INT_PTR CALLBACK pg_identity(HWND dlg, UINT msg, WPARAM wp, LPARAM) {
    auto& s = g.settings;
    auto sync = [dlg] { EnableWindow(GetDlgItem(dlg, IDC_SEND_CLIENT_NAME), !checked(dlg, IDC_ANONYMOUS)); };
    switch (msg) {
    case WM_INITDIALOG:
        set_text(dlg, IDC_IDENTITY_TEXT, L"User-Agent " SF_USER_AGENT_W L"  ·  peer ID " + widen(sf_peer_prefix()));
        check(dlg, IDC_SEND_CLIENT_NAME, s.send_client_name);
        check(dlg, IDC_ANONYMOUS, s.anonymous_mode);
        sync();
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_ANONYMOUS) { sync(); return TRUE; }
        break;
    case WM_PAGE_APPLY:
        s.send_client_name = checked(dlg, IDC_SEND_CLIENT_NAME);
        s.anonymous_mode = checked(dlg, IDC_ANONYMOUS);
        return page_result(dlg, true);
    }
    return FALSE;
}

static INT_PTR CALLBACK pg_system(HWND dlg, UINT msg, WPARAM, LPARAM) {
    auto& s = g.settings;
    switch (msg) {
    case WM_INITDIALOG:
        combo_add(dlg, IDC_PRIORITY, L"Normale (predefinita)");
        combo_add(dlg, IDC_PRIORITY, L"Sotto il normale");
        combo_add(dlg, IDC_PRIORITY, L"Bassa");
        combo_sel(dlg, IDC_PRIORITY, std::clamp(s.process_priority, 0, 2));
        return TRUE;
    case WM_PAGE_APPLY:
        s.process_priority = std::clamp(combo_get(dlg, IDC_PRIORITY), 0, 2);
        return page_result(dlg, true);
    }
    return FALSE;
}

static INT_PTR CALLBACK pg_performance(HWND dlg, UINT msg, WPARAM wp, LPARAM) {
    auto& s = g.settings;
    auto const& fields = tuning::memory_fields();
    switch (msg) {
    case WM_INITDIALOG: {
        for (std::size_t i = 0; i < fields.size() && i < 10; ++i) {
            set_text(dlg, IDC_FLABEL0 + static_cast<int>(i), fields[i].label);
            set_text(dlg, IDC_FUNIT0 + static_cast<int>(i), fields[i].unit);
        }
        for (auto const* n : tuning::kProfileNames) combo_add(dlg, IDC_PROFILE, n);
        int prof = 1;
        for (int i = 0; i < 3; ++i) if (widen(s.perf_profile) == tuning::kProfileNames[i]) prof = i;
        combo_sel(dlg, IDC_PROFILE, prof);
        combo_add(dlg, IDC_DISKIO, L"Predefinito (pread multithread + cache)");
        combo_add(dlg, IDC_DISKIO, L"pread (multithread + cache di scrittura)");
        combo_add(dlg, IDC_DISKIO, L"mmap (file mappati in memoria)");
        combo_add(dlg, IDC_DISKIO, L"POSIX (semplice, memoria minima)");
        combo_sel(dlg, IDC_DISKIO, std::clamp(s.disk_io, 0, 3));
        check(dlg, IDC_TRIM, s.trim_when_hidden);
        perf_fill(dlg, s.int_settings);
        set_text(dlg, IDC_HELPTEXT, L"Clic su un campo per la sua descrizione. I valori valgono subito, il motore I/O dal prossimo avvio.");
        perf_meminfo(dlg);
        SetTimer(dlg, 1, 2000, nullptr);
        return TRUE;
    }
    case WM_TIMER: if (IsWindowVisible(dlg)) perf_meminfo(dlg); return TRUE;
    case WM_DESTROY: KillTimer(dlg, 1); break;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id >= IDC_FIELD0 && id < IDC_FIELD0 + 10 && HIWORD(wp) == EN_SETFOCUS) {
            std::size_t i = static_cast<std::size_t>(id - IDC_FIELD0);
            if (i < fields.size()) set_text(dlg, IDC_HELPTEXT, fields[i].help);
            return TRUE;
        }
        if (id == IDC_APPLYPROFILE) { perf_fill(dlg, tuning::memory_profile(std::max(0, combo_get(dlg, IDC_PROFILE)))); return TRUE; }
        if (id == IDC_DEFAULTS) {
            std::map<std::string, int> defs;
            for (auto const& f : fields) { int v = 0; if (g.engine.get_int(f.name, false, v)) defs[f.name] = v; }
            perf_fill(dlg, defs);
            return TRUE;
        }
        break;
    }
    case WM_PAGE_APPLY: {
        std::map<std::string, int> values;
        for (std::size_t i = 0; i < fields.size() && i < 10; ++i) {
            long long v;
            if (!get_int(dlg, IDC_FIELD0 + static_cast<int>(i), fields[i].min, fields[i].max, v, fields[i].label)) return page_result(dlg, false);
            values[fields[i].name] = static_cast<int>(v) * fields[i].scale;
        }
        for (auto const& [k, v] : values) s.int_settings[k] = v;
        int prof = std::max(0, combo_get(dlg, IDC_PROFILE));
        auto preset = tuning::memory_profile(prof);
        bool same = true;
        for (auto const& [k, v] : preset) if (values[k] != v) same = false;
        s.perf_profile = same ? narrow(tuning::kProfileNames[prof]) : "Personalizzato";
        int disk = std::max(0, combo_get(dlg, IDC_DISKIO));
        if (disk != s.disk_io) MessageBoxW(dlg, L"Il nuovo motore di I/O su disco sarà usato al prossimo avvio di SeedFlow.", L"SeedFlow", MB_ICONINFORMATION);
        s.disk_io = disk;
        s.trim_when_hidden = checked(dlg, IDC_TRIM);
        return page_result(dlg, true);
    }
    }
    return FALSE;
}

struct PageDef { int page; int parent; wchar_t const* title; int tmpl; DLGPROC proc; icons::Id icon; };
static PageDef const kPages[] = {
    {PrefGeneral, -1, L"Generale", IDD_PG_GENERAL, pg_general, icons::IcSettings},
    {PrefFolders, -1, L"Cartelle", IDD_PG_FOLDERS, pg_folders, icons::IcFolder},
    {PrefConnection, -1, L"Connessione", IDD_PG_CONNECTION, pg_connection, icons::IcGlobe},
    {PrefBandwidth, -1, L"Banda", IDD_PG_BANDWIDTH, pg_bandwidth, icons::IcBandwidth},
    {PrefBitTorrent, -1, L"BitTorrent", IDD_PG_BITTORRENT, pg_bittorrent, icons::IcMagnet},
    {PrefQueue, -1, L"Code e ratio", IDD_PG_QUEUE, pg_queue, icons::IcRatio},
    {PrefIdentity, -1, L"Identità", IDD_PG_IDENTITY, pg_identity, icons::IcIdentity},
    {PrefAdvanced, -1, L"Avanzate", IDD_PG_SYSTEM, pg_system, icons::IcPreferences},
    {PrefPerformance, PrefAdvanced, L"Prestazioni", IDD_PG_PERFORMANCE, pg_performance, icons::IcCpu},
};
struct PrefsCtx {
    int start = PrefGeneral, current = -1;
    HWND pages[std::size(kPages)] = {};
    HTREEITEM items[std::size(kPages)] = {};
    HIMAGELIST il = nullptr;
    HFONT title_font = nullptr;
    bool applied = false;
};
static void prefs_show(HWND dlg, PrefsCtx& c, int index) {
    if (index < 0 || index >= static_cast<int>(std::size(kPages)) || index == c.current) return;
    if (c.current >= 0) ShowWindow(c.pages[c.current], SW_HIDE);
    c.current = index;
    ShowWindow(c.pages[index], SW_SHOW);
    set_text(dlg, IDC_PAGETITLE, kPages[index].title);
    TreeView_SelectItem(GetDlgItem(dlg, IDC_PREFTREE), c.items[index]);
}
static bool prefs_apply(HWND dlg, PrefsCtx& c) {
    // Pages write straight into g.settings: keep a copy so that a page refusing its
    // values (and a later Annulla) cannot leave half-applied settings to be persisted.
    AppSettings const backup = g.settings;
    for (int i = 0; i < static_cast<int>(std::size(kPages)); ++i) {
        if (!SendMessageW(c.pages[i], WM_PAGE_APPLY, 0, 0)) { g.settings = backup; prefs_show(dlg, c, i); return false; }
    }
    if (pref_autostart != autostart_enabled() || pref_autostart) {
        if (!set_autostart(pref_autostart, g.settings.start_minimized))
            MessageBoxW(dlg, L"Impossibile aggiornare l'avvio automatico (registro di Windows).", L"SeedFlow", MB_ICONWARNING);
    }
    apply_session_settings();
    apply_process_priority(g.settings.process_priority);
    persist();
    c.applied = true;
    return true;
}
static INT_PTR CALLBACK prefs_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* c = reinterpret_cast<PrefsCtx*>(GetWindowLongPtrW(dlg, DWLP_USER));
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        c = reinterpret_cast<PrefsCtx*>(lp);
        apply_window_style(dlg);
        HWND tree = GetDlgItem(dlg, IDC_PREFTREE);
        SetWindowTheme(tree, L"Explorer", nullptr);
        UINT dpi = GetDpiForWindow(dlg);
        int isz = MulDiv(16, static_cast<int>(dpi), 96);
        icons::Id ids[std::size(kPages)];
        for (std::size_t i = 0; i < std::size(kPages); ++i) ids[i] = kPages[i].icon;
        c->il = icons::make_imagelist(ids, static_cast<int>(std::size(kPages)), isz);
        TreeView_SetImageList(tree, c->il, TVSIL_NORMAL);
        TreeView_SetItemHeight(tree, isz + MulDiv(8, static_cast<int>(dpi), 96));
        // bold page title
        LOGFONTW lf{};
        GetObjectW(reinterpret_cast<HFONT>(SendMessageW(dlg, WM_GETFONT, 0, 0)), sizeof(lf), &lf);
        lf.lfWeight = FW_SEMIBOLD;
        lf.lfHeight = lf.lfHeight * 5 / 4;
        c->title_font = CreateFontIndirectW(&lf);
        SendDlgItemMessageW(dlg, IDC_PAGETITLE, WM_SETFONT, reinterpret_cast<WPARAM>(c->title_font), FALSE);
        RECT area;
        GetWindowRect(GetDlgItem(dlg, IDC_PAGEAREA), &area);
        MapWindowPoints(nullptr, dlg, reinterpret_cast<POINT*>(&area), 2);
        for (std::size_t i = 0; i < std::size(kPages); ++i) {
            auto const& p = kPages[i];
            HWND page = CreateDialogParamW(g.inst, MAKEINTRESOURCEW(p.tmpl), dlg, p.proc, 0);
            c->pages[i] = page;
            SetWindowPos(page, GetDlgItem(dlg, IDC_PAGEAREA), area.left, area.top, area.right - area.left, area.bottom - area.top, SWP_NOACTIVATE | SWP_HIDEWINDOW);
            TVINSERTSTRUCTW ins{};
            ins.hParent = p.parent >= 0 ? c->items[p.parent] : TVI_ROOT;
            ins.hInsertAfter = TVI_LAST;
            ins.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_IMAGE | TVIF_SELECTEDIMAGE;
            ins.item.pszText = const_cast<wchar_t*>(p.title);
            ins.item.lParam = static_cast<LPARAM>(i);
            ins.item.iImage = ins.item.iSelectedImage = static_cast<int>(i);
            c->items[i] = TreeView_InsertItem(tree, &ins);
        }
        for (std::size_t i = 0; i < std::size(kPages); ++i) if (kPages[i].parent < 0) TreeView_Expand(tree, c->items[i], TVE_EXPAND);
        int start = 0;
        for (std::size_t i = 0; i < std::size(kPages); ++i) if (kPages[i].page == c->start) start = static_cast<int>(i);
        prefs_show(dlg, *c, start);
        SetFocus(tree);
        return FALSE;
    }
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lp);
        if (c && nm->idFrom == IDC_PREFTREE && nm->code == TVN_SELCHANGEDW) {
            auto* tv = reinterpret_cast<NMTREEVIEWW*>(lp);
            prefs_show(dlg, *c, static_cast<int>(tv->itemNew.lParam));
            return TRUE;
        }
        break;
    }
    case WM_COMMAND:
        if (!c) break;
        switch (LOWORD(wp)) {
        case IDOK: if (prefs_apply(dlg, *c)) EndDialog(dlg, IDOK); return TRUE;
        case IDC_APPLYNOW: prefs_apply(dlg, *c); return TRUE;
        case IDCANCEL: EndDialog(dlg, IDCANCEL); return TRUE;
        }
        break;
    case WM_DESTROY:
        if (c) {
            TreeView_SetImageList(GetDlgItem(dlg, IDC_PREFTREE), nullptr, TVSIL_NORMAL);
            if (c->il) ImageList_Destroy(c->il);
            if (c->title_font) DeleteObject(c->title_font);
        }
        break;
    }
    return FALSE;
}
bool dlg_preferences(HWND owner, int page) {
    PrefsCtx ctx;
    ctx.start = page;
    DialogBoxParamW(g.inst, MAKEINTRESOURCEW(IDD_PREFS), owner, prefs_proc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.applied;
}


} // namespace sf
