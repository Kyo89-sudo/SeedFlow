// SeedFlow - dialogs: network diagnostics, statistics, About and help.
#include "dlg_internal.hpp"

namespace sf {

// ------------------------------------------------------------------ diagnostics
static int firewall_state = -2; // -2 not checked
static std::wstring diagnostics_report() {
    auto n = g.engine.network();
    std::wstring text, tip;
    NetState st = evaluate_network(n, g.port_check, text, tip);
    std::wstring r;
    auto line = [&](std::wstring const& s) { r += s + L"\r\n"; };
    auto yn = [](bool b) { return b ? std::wstring(L"sì") : std::wstring(L"no"); };
    line(L"STATO: " + text);
    line(L"  " + tip);
    line(L"");
    line(L"PORTA DI ASCOLTO " + std::to_wstring(n.port) + L" — in ascolto: " + yn(n.listening));
    if (n.listen.empty()) line(n.listening ? L"  in ascolto (dettaglio dei socket non disponibile)" : L"  nessun socket in ascolto");
    for (auto const& l : n.listen)
        line(L"  " + std::wstring(l.ok ? L"[OK]   " : L"[ERR]  ") + widen(l.address) + L":" + std::to_wstring(l.port) + L"  " + widen(l.type) + (l.ok ? L"" : L"  — " + widen(l.error)));
    line(L"");
    line(L"MAPPATURA PORTA SUL ROUTER  (UPnP: " + yn(n.upnp) + L", NAT-PMP: " + yn(n.natpmp) + L")");
    if (n.portmaps.empty()) line(n.upnp || n.natpmp ? L"  nessuna risposta dal router (UPnP/NAT-PMP disattivato sul router o non supportato)" : L"  disattivata");
    for (auto const& m : n.portmaps)
        line(L"  " + std::wstring(m.ok ? L"[OK]   " : L"[ERR]  ") + widen(m.transport) + L" " + widen(m.protocol) +
             (m.ok ? L"  porta esterna " + std::to_wstring(m.external_port) : L"  — " + widen(m.error)) + (m.local.empty() ? L"" : L"  (" + widen(m.local) + L")"));
    for (auto const& m : n.portmaps)
        if (m.ok && m.external_port > 0 && m.external_port != n.port)
            line(L"  ATTENZIONE: il router ha assegnato la porta esterna " + std::to_wstring(m.external_port) + L" " + widen(m.protocol) +
                 L" invece della " + std::to_wstring(n.port) + L": la " + std::to_wstring(n.port) + L" " + widen(m.protocol) +
                 L" \u00E8 gi\u00E0 occupata sul router (altro dispositivo, inoltro manuale o vecchia mappatura UPnP).");
    line(L"");
    line(L"CONNESSIONI");
    line(L"  Connessioni in ingresso da Internet: " + yn(n.has_incoming) + L"  (totale accettate: " + fmt_int(n.incoming_connections) + L")");
    line(L"  Peer connessi: " + fmt_int(n.peers_connected));
    line(L"  DHT: " + (n.dht ? fmt_int(n.dht_nodes) + L" nodi" : std::wstring(L"disattivato")) + L"   PeX: " + yn(n.pex) + L"   LSD: " + yn(n.lsd));
    line(L"  Tempo dall'avvio: " + fmt_duration(n.uptime));
    line(L"");
    bool const current_check = g.port_check.done && g.port_check.port == n.port;
    line(L"INDIRIZZI");
    line(L"  IP esterno visto dai peer: " + (n.external_ip.empty() ? std::wstring(L"non ancora noto") : widen(n.external_ip)));
    if (current_check && g.port_check.success) line(L"  IP esterno (verifica online): " + widen(g.port_check.ip));
    std::string ext = current_check && g.port_check.success && !g.port_check.ip.empty() ? g.port_check.ip : n.external_ip;
    if (is_cgnat(ext)) line(L"  ATTENZIONE: indirizzo CGNAT (100.64.0.0/10). Il provider condivide l'IP: la porta non si può aprire senza IP pubblico.");
    else if (is_private_ipv4(ext)) line(L"  ATTENZIONE: l'IP esterno è privato: probabile doppio NAT.");
    for (auto const& a : local_adapters()) line(L"  " + a);
    line(L"");
    line(L"VERIFICA ONLINE (ifconfig.co)");
    if (g.port_check_running) line(L"  in corso…");
    else if (!current_check) line(L"  non eseguita: premi «Verifica porta online».");
    else if (!g.port_check.success) line(L"  non riuscita: " + widen(g.port_check.status));
    else line(L"  porta " + std::to_wstring(n.port) + L" TCP: " + (g.port_check.reachable ? L"RAGGIUNGIBILE" : L"NON raggiungibile") +
              L" (" + fmt_date(g.port_check.when) + L")" + (g.port_check.status.empty() ? L"" : L" — " + widen(g.port_check.status)));
    line(L"");
    line(L"FIREWALL DI WINDOWS");
    line(firewall_state == 1 ? L"  regola in ingresso «" + std::wstring(kFirewallRule) + L"» presente"
        : firewall_state == 0 ? L"  regola specifica assente (Windows potrebbe aver creato la sua al primo avvio: se la porta risulta chiusa, aggiungila)"
        : L"  stato non verificabile");
    line(L"");
    line(L"SUGGERIMENTI");
    if (st == NetState::NotListening) line(L"  • Cambia porta in Preferenze > Connessione: quella attuale è occupata.");
    if (st == NetState::Firewalled || (current_check && g.port_check.success && !g.port_check.reachable)) {
        line(L"  • Abilita UPnP sul router oppure inoltra manualmente la porta " + std::to_wstring(n.port) + L" TCP+UDP verso questo PC.");
        line(L"  • Verifica che il firewall di Windows (o un antivirus) consenta SeedFlow in ingresso.");
        line(L"  • Con CGNAT chiedi al provider un IP pubblico (spesso gratuito per le FTTH).");
    }
    bool port_mismatch = false;
    for (auto const& m : n.portmaps) if (m.ok && m.external_port > 0 && m.external_port != n.port) port_mismatch = true;
    if (port_mismatch)
        line(L"  • Porta esterna diversa: nella pagina UPnP/port forwarding del router elimina le vecchie regole sulla porta " + std::to_wstring(n.port) +
             L" (o riavvia il router), oppure scegli un'altra porta in Preferenze > Connessione. Senza la stessa porta UDP, uTP e DHT in ingresso funzionano peggio.");
    if (st == NetState::Open && !port_mismatch) line(L"  • Nessun problema rilevato.");
    return r;
}
static INT_PTR CALLBACK diag_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM) {
    switch (msg) {
    case WM_INITDIALOG:
        set_mono(dlg, IDC_REPORT);
        SendDlgItemMessageW(dlg, IDC_STATUS, WM_SETFONT, reinterpret_cast<WPARAM>(g.bold), TRUE);
        if (firewall_state == -2) firewall_state = firewall_rule_exists();
        set_text(dlg, IDC_REPORT, diagnostics_report());
        set_text(dlg, IDC_STATUS, g.net_text + L" — " + g.net_tip);
        SetTimer(dlg, 1, 3000, nullptr);
        return TRUE;
    case WM_TIMER:
    case WM_APP_PORTCHECK + 100: {
        int pos = static_cast<int>(SendDlgItemMessageW(dlg, IDC_REPORT, EM_GETFIRSTVISIBLELINE, 0, 0));
        set_text(dlg, IDC_REPORT, diagnostics_report());
        SendDlgItemMessageW(dlg, IDC_REPORT, EM_LINESCROLL, 0, pos);
        set_text(dlg, IDC_STATUS, g.net_text + L" — " + g.net_tip);
        EnableWindow(GetDlgItem(dlg, IDC_CHECKPORT), !g.port_check_running);
        return TRUE;
    }
    case WM_SIZE: {
        RECT rc; GetClientRect(dlg, &rc);
        int m = scale(12), bh = scale(26);
        SetWindowPos(GetDlgItem(dlg, IDC_STATUS), nullptr, m, m, rc.right - 2 * m, scale(30), SWP_NOZORDER);
        SetWindowPos(GetDlgItem(dlg, IDC_REPORT), nullptr, m, m + scale(34), rc.right - 2 * m, rc.bottom - 3 * m - bh - scale(34), SWP_NOZORDER);
        int y = rc.bottom - m - bh;
        int ids[] = {IDC_CHECKPORT, IDC_REFRESH, IDC_FIREWALL, IDC_COPY};
        int x = m;
        for (int id : ids) {
            RECT br; GetWindowRect(GetDlgItem(dlg, id), &br);
            int w = br.right - br.left;
            SetWindowPos(GetDlgItem(dlg, id), nullptr, x, y, w, bh, SWP_NOZORDER);
            x += w + scale(6);
        }
        RECT cr; GetWindowRect(GetDlgItem(dlg, IDCANCEL), &cr);
        SetWindowPos(GetDlgItem(dlg, IDCANCEL), nullptr, rc.right - m - (cr.right - cr.left), y, cr.right - cr.left, bh, SWP_NOZORDER);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_CHECKPORT:
            start_port_check(g.main);
            EnableWindow(GetDlgItem(dlg, IDC_CHECKPORT), FALSE);
            set_text(dlg, IDC_REPORT, diagnostics_report());
            return TRUE;
        case IDC_REFRESH: firewall_state = firewall_rule_exists(); SendMessageW(dlg, WM_TIMER, 1, 0); return TRUE;
        case IDC_FIREWALL: {
            std::wstring m;
            add_firewall_rule(m);
            firewall_state = firewall_rule_exists();
            MessageBoxW(dlg, m.c_str(), L"SeedFlow", MB_ICONINFORMATION);
            SendMessageW(dlg, WM_TIMER, 1, 0);
            return TRUE;
        }
        case IDC_COPY: copy_to_clipboard(dlg, get_text(dlg, IDC_REPORT)); return TRUE;
        case IDCANCEL: case IDOK: KillTimer(dlg, 1); EndDialog(dlg, IDCANCEL); return TRUE;
        }
        break;
    }
    return FALSE;
}
void dlg_diagnostics(HWND owner) { DialogBoxParamW(g.inst, MAKEINTRESOURCEW(IDD_DIAG), owner, diag_proc, 0); }

// ------------------------------------------------------------------ statistics
static std::wstring stats_report() {
    auto c = g.engine.counters();
    auto const& st = g.settings.stats;
    auto m = memory_usage();
    std::int64_t down = 0, up = 0;
    int dl = 0, seeding = 0, paused = 0;
    for (auto const& r : g.rows) {
        down += r.v.download_rate; up += r.v.upload_rate;
        if (r.v.paused && !r.v.auto_managed) ++paused; else if (r.v.seeding) ++seeding; else ++dl;
    }
    std::wstring r;
    auto line = [&](std::wstring const& k, std::wstring const& v) {
        std::wstring key = k;
        if (key.size() < 34) key.append(34 - key.size(), L' ');
        r += L"  " + key + v + L"\r\n";
    };
    auto title = [&](wchar_t const* t) { r += std::wstring(t) + L"\r\n"; };
    title(L"SESSIONE CORRENTE");
    line(L"Durata", fmt_duration(c.uptime));
    line(L"Scaricati (dati utili)", fmt_bytes(c.recv_payload));
    line(L"Caricati (dati utili)", fmt_bytes(c.sent_payload));
    line(L"Ratio di sessione", fmt_ratio(effective_ratio(c.recv_payload, c.sent_payload, 0), c.recv_payload || c.sent_payload));
    line(L"Traffico totale ↓ / ↑", fmt_bytes(c.recv_bytes + c.recv_ip_overhead) + L" / " + fmt_bytes(c.sent_bytes + c.sent_ip_overhead));
    line(L"Overhead protocollo+IP ↓ / ↑", fmt_bytes(std::max<std::int64_t>(0, c.recv_bytes - c.recv_payload) + c.recv_ip_overhead) + L" / " +
         fmt_bytes(std::max<std::int64_t>(0, c.sent_bytes - c.sent_payload) + c.sent_ip_overhead));
    line(L"Tracker ↓ / ↑", fmt_bytes(c.recv_tracker) + L" / " + fmt_bytes(c.sent_tracker));
    line(L"DHT ↓ / ↑", fmt_bytes(c.dht_bytes_in) + L" / " + fmt_bytes(c.dht_bytes_out));
    line(L"Dati scartati (hash errati/doppi)", fmt_bytes(c.recv_failed + c.recv_redundant));
    line(L"Pezzi verificati / falliti", fmt_int(c.piece_passed) + L" / " + fmt_int(c.piece_failed));
    line(L"Velocità attuale ↓ / ↑", fmt_speed0(down) + L" / " + fmt_speed0(up));
    line(L"Peer connessi (TCP / uTP)", fmt_int(c.peers_connected) + L" (" + fmt_int(c.tcp_peers) + L" / " + fmt_int(c.utp_peers) + L")");
    line(L"Connessioni in ingresso", fmt_int(c.incoming_connections));
    line(L"Peer bannati", fmt_int(c.banned_peers));
    line(L"Torrent (download/seed/pausa)", std::to_wstring(dl) + L" / " + std::to_wstring(seeding) + L" / " + std::to_wstring(paused));
    r += L"\r\n";
    title((L"STORICO (dal " + fmt_date(static_cast<std::time_t>(st.since)) + L", inclusi i torrent rimossi)").c_str());
    line(L"Scaricati", fmt_bytes(st.downloaded));
    line(L"Caricati", fmt_bytes(st.uploaded));
    line(L"Ratio globale", fmt_ratio(effective_ratio(st.downloaded, st.uploaded, 0), st.downloaded || st.uploaded));
    line(L"Tempo di esecuzione", fmt_duration(st.runtime));
    line(L"Avvii", fmt_int(st.launches));
    line(L"Torrent aggiunti / completati", fmt_int(st.added) + L" / " + fmt_int(st.completed));
    line(L"Picco ↓ / ↑", fmt_speed0(st.peak_down) + L" / " + fmt_speed0(st.peak_up));
    r += L"\r\n";
    title(L"MEMORIA");
    line(L"Working set (Task Manager)", fmt_bytes(static_cast<std::int64_t>(m.working_set)));
    line(L"Memoria privata", fmt_bytes(static_cast<std::int64_t>(m.private_bytes)));
    line(L"Picco working set", fmt_bytes(static_cast<std::int64_t>(m.peak_working_set)));
    line(L"Buffer disco libtorrent in uso", fmt_bytes(c.disk_blocks_in_use * 16384));
    line(L"Blocchi in cache di scrittura", fmt_bytes(c.cached_blocks * 16384));
    line(L"Operazioni disco in coda", fmt_int(c.queued_disk_jobs));
    line(L"Motore I/O disco", widen(g.engine.disk_io_name()));
    line(L"Profilo prestazioni", g.settings.perf_profile.empty() ? L"predefinito" : widen(g.settings.perf_profile));
    return r;
}
static INT_PTR CALLBACK stats_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM) {
    switch (msg) {
    case WM_INITDIALOG:
        set_mono(dlg, IDC_REPORT);
        set_text(dlg, IDC_REPORT, stats_report());
        SetTimer(dlg, 1, 2000, nullptr);
        return TRUE;
    case WM_TIMER: {
        int pos = static_cast<int>(SendDlgItemMessageW(dlg, IDC_REPORT, EM_GETFIRSTVISIBLELINE, 0, 0));
        set_text(dlg, IDC_REPORT, stats_report());
        SendDlgItemMessageW(dlg, IDC_REPORT, EM_LINESCROLL, 0, pos);
        return TRUE;
    }
    case WM_SIZE: {
        RECT rc; GetClientRect(dlg, &rc);
        int m = scale(12), bh = scale(26);
        SetWindowPos(GetDlgItem(dlg, IDC_REPORT), nullptr, m, m, rc.right - 2 * m, rc.bottom - 3 * m - bh, SWP_NOZORDER);
        int y = rc.bottom - m - bh;
        RECT b1; GetWindowRect(GetDlgItem(dlg, IDC_RESETSTATS), &b1);
        SetWindowPos(GetDlgItem(dlg, IDC_RESETSTATS), nullptr, m, y, b1.right - b1.left, bh, SWP_NOZORDER);
        RECT b2; GetWindowRect(GetDlgItem(dlg, IDC_COPY), &b2);
        SetWindowPos(GetDlgItem(dlg, IDC_COPY), nullptr, m + (b1.right - b1.left) + scale(6), y, b2.right - b2.left, bh, SWP_NOZORDER);
        RECT b3; GetWindowRect(GetDlgItem(dlg, IDCANCEL), &b3);
        SetWindowPos(GetDlgItem(dlg, IDCANCEL), nullptr, rc.right - m - (b3.right - b3.left), y, b3.right - b3.left, bh, SWP_NOZORDER);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_RESETSTATS:
            if (MessageBoxW(dlg, L"Azzerare le statistiche storiche (scaricati, caricati, tempi, contatori)?", L"SeedFlow", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) == IDYES) {
                g.settings.stats = GlobalStats();
                g.settings.stats.since = static_cast<std::int64_t>(std::time(nullptr));
                g.settings.stats.launches = 1;
                persist();
                SendMessageW(dlg, WM_TIMER, 1, 0);
            }
            return TRUE;
        case IDC_COPY: copy_to_clipboard(dlg, get_text(dlg, IDC_REPORT)); return TRUE;
        case IDCANCEL: case IDOK: KillTimer(dlg, 1); EndDialog(dlg, IDCANCEL); return TRUE;
        }
        break;
    }
    return FALSE;
}
void dlg_stats(HWND owner) { DialogBoxParamW(g.inst, MAKEINTRESOURCEW(IDD_STATS), owner, stats_proc, 0); }

// ------------------------------------------------------------------ about
static std::wstring windows_version() {
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOEXW*);
    OSVERSIONINFOEXW v{};
    v.dwOSVersionInfoSize = sizeof(v);
    if (auto fn = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")))) fn(&v);
    std::wstring name = v.dwBuildNumber >= 22000 ? L"Windows 11" : L"Windows 10";
    return name + L" (build " + std::to_wstring(v.dwBuildNumber) + L")";
}
// Version line of the About box, always built from src/version.h.
std::wstring about_version_line() {
    return L"Versione " SF_VERSION_WSTRING L" (Win32 nativa) — x64";
}
// Technical details of the About box (also what "Copia info di sistema" copies).
static std::wstring about_text() {
    std::wstring t;
    auto line = [&](std::wstring const& s) { t += s + L"\r\n"; };
    line(L"Motore: libtorrent-rasterbar " + widen(Engine::libtorrent_version()) + L" (ABI " + std::to_wstring(g.engine.abi_version()) + L")");
    line(L"I/O disco: " + widen(g.engine.disk_io_name()));
#if defined(_MSC_VER)
    line(L"Compilato con MSVC " + std::to_wstring(_MSC_VER) + L", " + widen(__DATE__));
#elif defined(__clang__)
    line(L"Compilato con clang " + widen(__clang_version__) + L", " + widen(__DATE__));
#endif
    line(L"Sistema: " + windows_version());
    line(L"Identità: " SF_USER_AGENT_W L", peer ID " + widen(sf_peer_prefix()));
    line(L"Porta di ascolto: " + std::to_wstring(g.settings.port));
    line(L"Dati e impostazioni: " + app_data_dir().wstring());
    line(L"Cartella di download: " + widen(download_dir()));
    line(L"");
    line(L"Licenza: GNU GPL v3 (GPL-3.0-only).");
    line(L"Componenti di terze parti:");
    line(L"  • libtorrent-rasterbar — Arvid Norberg e collaboratori, licenza BSD 3-clause");
    line(L"  • Boost C++ Libraries — Boost Software License 1.0");
    line(L"  • OpenSSL (se incluso nella build) — Apache License 2.0");
    line(L"  • Icone e grafica: disegni originali SeedFlow (sorgenti SVG in res/icons)");
    return t;
}
static INT_PTR CALLBACK about_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_INITDIALOG: {
        HICON big = static_cast<HICON>(LoadImageW(g.inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, scale(48), scale(48), 0));
        SendDlgItemMessageW(dlg, IDC_LOGO, STM_SETICON, reinterpret_cast<WPARAM>(big), 0);
        SetWindowLongPtrW(dlg, DWLP_USER, reinterpret_cast<LONG_PTR>(big));
        SendDlgItemMessageW(dlg, IDC_TITLE, WM_SETFONT, reinterpret_cast<WPARAM>(g.big), TRUE);
        set_text(dlg, IDC_VERSION, about_version_line());
        set_text(dlg, IDC_ABOUT_DESC, L"Client BitTorrent nativo per Windows: download, seeding e creazione di torrent "
                                      L"v1/v2/ibridi in un unico eseguibile, leggero e senza pubblicità.");
        set_text(dlg, IDC_REPORT, about_text());
        return TRUE;
    }
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lp);
        if (nm->idFrom == IDC_LINK && (nm->code == NM_CLICK || nm->code == NM_RETURN)) {
            open_path(reinterpret_cast<NMLINK*>(lp)->item.szUrl);
            return TRUE;
        }
        break;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_COPY: copy_to_clipboard(dlg, SF_DISPLAY_VERSION_W L"\r\n" + about_text()); return TRUE;
        case IDC_DATAFOLDER: open_path(app_data_dir().wstring()); return TRUE;
        case IDOK: case IDCANCEL: {
            if (auto big = reinterpret_cast<HICON>(GetWindowLongPtrW(dlg, DWLP_USER))) DestroyIcon(big);
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        }
        break;
    }
    return FALSE;
}
void dlg_about(HWND owner) { DialogBoxParamW(g.inst, MAKEINTRESOURCEW(IDD_ABOUT), owner, about_proc, 0); }

// ------------------------------------------------------------------ help
wchar_t const* const kProjectUrl = L"https://github.com/Kyo89-sudo/SeedFlow";
wchar_t const* const kReleasesUrl = L"https://github.com/Kyo89-sudo/SeedFlow/releases";
wchar_t const* const kIssuesUrl = L"https://github.com/Kyo89-sudo/SeedFlow/issues/new";

// Copies version and system details, then opens a new issue on GitHub.
void report_problem(HWND owner) {
    bool const copied = copy_to_clipboard(owner, SF_DISPLAY_VERSION_W L"\r\n" + about_text());
    MessageBoxW(owner, copied
        ? L"Le informazioni su versione e sistema sono state copiate negli appunti.\n\n"
          L"Ora si apre la pagina per segnalare il problema su GitHub: descrivi cosa è successo e cosa ti aspettavi, "
          L"poi incolla le informazioni (Ctrl+V). Se serve, allega anche le righe del tab Log."
        : L"Ora si apre la pagina per segnalare il problema su GitHub: descrivi cosa è successo e cosa ti aspettavi.",
        L"Segnala un problema", MB_ICONINFORMATION);
    open_path(kIssuesUrl);
}



} // namespace sf
