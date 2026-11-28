// SeedFlow - main window, menu and toolbar commands (start, pause, remove, queue, folders, clipboard).
#include "mw_internal.hpp"

namespace sf {

// ------------------------------------------------------------------ commands
bool confirm_remove(std::vector<int> const& ids, bool delete_files) {
    if (!delete_files && !g.settings.confirm_remove) return true;
    std::wstring what = ids.size() == 1 ? L"«" + widen(row_by_id(ids[0]) ? row_by_id(ids[0])->v.name : "") + L"»"
                                        : std::to_wstring(ids.size()) + L" torrent";
    std::wstring msg = delete_files
        ? L"Rimuovere " + what + L" e CANCELLARE DEFINITIVAMENTE i file scaricati dal disco?\n\nL'operazione non può essere annullata."
        : L"Rimuovere " + what + L" dall'elenco?\nI file scaricati restano sul disco.";
    return MessageBoxW(g.main, msg.c_str(), L"SeedFlow", (delete_files ? MB_ICONWARNING : MB_ICONQUESTION) | MB_YESNO | MB_DEFBUTTON2) == IDYES;
}
static void remove_selected(bool delete_files) {
    auto ids = selected_ids();
    if (ids.empty() || !confirm_remove(ids, delete_files)) return;
    for (int id : ids) {
        Row const* r = row_by_id(id);
        std::string hash = r ? r->v.hash : g.engine.hash_of(id);
        std::wstring name = r ? widen(r->v.name) : L"";
        if (g.engine.remove(id, delete_files)) {
            g.settings.torrents.erase(hash);
            log_line((delete_files ? L"Rimosso con cancellazione file: " : L"Rimosso: ") + name);
        }
    }
    persist();
    refresh_now();
}
// libtorrent keeps only unfinished torrents in the download queue: seeds and
// finished torrents have queue position -1 and ignore queue moves.
static std::vector<std::pair<int, int>> selected_queued() {   // (queue position, id)
    std::vector<std::pair<int, int>> out;
    for (int id : selected_ids())
        if (Row const* r = row_by_id(id); r && r->v.queue_position >= 0) out.emplace_back(r->v.queue_position, id);
    return out;
}
void update_queue_buttons() {
    bool const any = !selected_ids().empty();
    for (int cmd : {ID_T_QUP, ID_T_QDOWN})
        SendMessageW(g.toolbar, TB_ENABLEBUTTON, static_cast<WPARAM>(cmd), MAKELPARAM(any ? TRUE : FALSE, 0));
}
// Moves the selected torrents outside the libtorrent queue within SeedFlow's own order.
static void move_unqueued(int action) {
    std::vector<Row const*> list;
    for (auto const& r : g.rows) if (r.v.queue_position < 0) list.push_back(&r);
    std::sort(list.begin(), list.end(), [](Row const* a, Row const* b) { return a->number < b->number; });
    auto const sel = selected_ids();
    auto selected = [&](Row const* r) { return std::find(sel.begin(), sel.end(), r->v.id) != sel.end(); };
    if (action == 0) {
        for (std::size_t i = 1; i < list.size(); ++i)
            if (selected(list[i]) && !selected(list[i - 1])) std::swap(list[i], list[i - 1]);
    } else if (action == 1) {
        for (std::size_t i = list.size(); i-- > 1;)
            if (selected(list[i - 1]) && !selected(list[i])) std::swap(list[i], list[i - 1]);
    } else {
        std::stable_partition(list.begin(), list.end(), [&](Row const* r) { return action == 2 ? selected(r) : !selected(r); });
    }
    int index = 0;
    for (Row const* r : list) meta_for(r->v.hash).order = ++index;
}
static void queue_selected(int action) {   // 0 up, 1 down, 2 top, 3 bottom
    auto items = selected_queued();
    // Download queue (libtorrent): move in an order that keeps a multiple selection together.
    std::sort(items.begin(), items.end());
    if (action == 1 || action == 2) std::reverse(items.begin(), items.end());
    for (auto const& [pos, id] : items) g.engine.queue(id, action);
    // Seeding / finished torrents: SeedFlow's own order (libtorrent has no queue for them).
    if (items.size() < selected_ids().size()) { move_unqueued(action); persist(); }
    refresh_now();
}
static void for_selected(void (*fn)(int)) {
    for (int id : selected_ids()) fn(id);
    refresh_now();
}
static void start_selected(bool force) {
    for (int id : selected_ids()) {
        if (force) g.engine.force_start(id); else g.engine.pause(id, false);
        // A manual restart of a torrent that already reached its ratio must not be
        // paused/removed again immediately: mark the action as done.
        if (Row const* r = row_by_id(id)) {
            auto& meta = meta_for(r->v.hash);
            double limit = 0; int action = 0;
            if (ratio_target(meta, limit, action) && r->ratio >= limit && !meta.ratio_done) {
                meta.ratio_done = true;
                log_line(L"Limite ratio già raggiunto per «" + widen(r->v.name) + L"»: l'azione non verrà ripetuta finché non cambi il limite.");
            }
        }
    }
    persist();
    refresh_now();
}
static void copy_magnet() {
    std::wstring all;
    for (int id : selected_ids()) {
        std::string m;
        if (g.engine.magnet_uri(id, m)) { if (!all.empty()) all += L"\r\n"; all += widen(m); }
    }
    if (all.empty()) { MessageBoxW(g.main, L"Magnet non disponibile.", L"SeedFlow", MB_ICONWARNING); return; }
    if (copy_to_clipboard(g.main, all)) set_pane_text(pane_shown(4) ? 4 : status_pane_at(pane_count(g.settings.status_panes) - 1), L"Magnet copiato negli appunti");
}
void open_selected_folder() {
    auto ids = selected_ids();
    if (ids.empty()) return;
    Row const* r = row_by_id(ids[0]);
    if (!r) return;
    fs::path p = fs::path(widen(r->v.save_path)) / fs::path(widen(r->v.name));
    std::error_code ec;
    if (!r->v.name.empty() && fs::exists(p, ec)) open_folder_select(p.wstring());
    else open_path(widen(r->v.save_path));
}
static void tracker_add() {
    int id = detail_id();
    if (!id) return;
    std::wstring text;
    if (!dlg_trackers(g.main, text)) return;
    int max_tier = -1;
    for (auto const& t : g.engine.trackers(id)) max_tier = std::max(max_tier, t.tier);
    int tier = max_tier + 1, added = 0;
    bool blank = false;
    std::wstring line;
    std::wstring errors;
    auto flush = [&]() {
        std::wstring u = line;
        while (!u.empty() && iswspace(u.back())) u.pop_back();
        while (!u.empty() && iswspace(u.front())) u.erase(u.begin());
        line.clear();
        if (u.empty()) { blank = true; return; }
        if (blank && added) { ++tier; }
        blank = false;
        std::string err;
        if (g.engine.add_tracker(id, narrow(u), tier, err)) ++added;
        else errors += widen(err) + L"\n";
    };
    for (wchar_t ch : text) { if (ch == L'\n') flush(); else if (ch != L'\r') line += ch; }
    flush();
    if (!errors.empty()) MessageBoxW(g.main, (L"Alcuni tracker non sono stati aggiunti:\n\n" + errors).c_str(), L"SeedFlow", MB_ICONWARNING);
    log_line(std::to_wstring(added) + L" tracker aggiunti.");
    refresh_trackers(id);
}
static std::vector<std::wstring> selected_tracker_urls() {
    std::vector<std::wstring> urls;
    auto const& keys = lv_keys[g.trackers];
    for (int i = -1; (i = ListView_GetNextItem(g.trackers, i, LVNI_SELECTED)) >= 0;)
        if (i < static_cast<int>(keys.size()) && keys[static_cast<std::size_t>(i)].rfind(L"** [", 0) != 0) urls.push_back(keys[static_cast<std::size_t>(i)]);
    return urls;
}
static void tracker_remove() {
    int id = detail_id();
    auto urls = selected_tracker_urls();
    if (!id || urls.empty()) return;
    std::wstring msg = urls.size() == 1 ? L"Rimuovere il tracker\n" + urls[0] + L" ?" : L"Rimuovere " + std::to_wstring(urls.size()) + L" tracker?";
    if (MessageBoxW(g.main, msg.c_str(), L"SeedFlow", MB_ICONQUESTION | MB_YESNO) != IDYES) return;
    for (auto const& u : urls) g.engine.remove_tracker(id, narrow(u));
    refresh_trackers(id);
}
static void set_file_priority(int prio) {
    int id = detail_id();
    if (!id) return;
    auto const& keys = lv_keys[g.files];
    for (int i = -1; (i = ListView_GetNextItem(g.files, i, LVNI_SELECTED)) >= 0;)
        if (i < static_cast<int>(keys.size())) g.engine.file_priority(id, _wtoi(keys[static_cast<std::size_t>(i)].c_str()), prio);
    refresh_files(id);
}
void open_selected_file() {
    int id = detail_id();
    Row const* r = row_by_id(id);
    int i = ListView_GetNextItem(g.files, -1, LVNI_SELECTED);
    if (!r || i < 0 || i >= static_cast<int>(last_files.size())) return;
    fs::path p = fs::path(widen(r->v.save_path)) / fs::path(widen(last_files[static_cast<std::size_t>(i)].path));
    std::error_code ec;
    if (fs::exists(p, ec)) open_folder_select(p.wstring());
}

void on_command(int cmd) {
    switch (cmd) {
    case ID_FILE_OPEN: open_torrent_dialog(); break;
    case ID_FILE_MAGNET: {
        std::vector<std::string> magnets;
        std::string folder = download_dir();
        bool paused = g.settings.start_paused;
        if (dlg_magnet(g.main, magnets, folder, paused)) { remember_dir(folder); add_magnets(magnets, folder, paused); }
        break;
    }
    case ID_FILE_CREATE: dlg_create_torrent(g.main); break;
    case ID_FILE_PASTE: {
        std::wstring clip = clipboard_text(g.main);
        std::vector<std::string> magnets;
        std::wstring line;
        auto take = [&]() { auto p = line.find(L"magnet:?"); if (p != std::wstring::npos) magnets.push_back(narrow(line.substr(p))); line.clear(); };
        for (wchar_t ch : clip) { if (ch == L'\n' || ch == L' ' || ch == L'\t') take(); else if (ch != L'\r') line += ch; }
        take();
        if (magnets.empty()) MessageBoxW(g.main, L"Negli appunti non c'è nessun magnet link.", L"SeedFlow", MB_ICONINFORMATION);
        else add_magnets(magnets, download_dir(), g.settings.start_paused);
        break;
    }
    case ID_FILE_EXIT: g.exiting = true; DestroyWindow(g.main); break;
    case ID_OPT_CLOSETRAY: g.settings.close_to_tray = !g.settings.close_to_tray; persist(); break;
    case ID_OPT_MINTRAY: g.settings.minimize_to_tray = !g.settings.minimize_to_tray; persist(); break;
    case ID_OPT_STARTPAUSED: g.settings.start_paused = !g.settings.start_paused; persist(); break;
    case ID_OPT_CONFIRMREMOVE: g.settings.confirm_remove = !g.settings.confirm_remove; persist(); break;
    case ID_OPT_PREFS: if (dlg_preferences(g.main)) refresh_now(); break;
    case ID_TOOLS_WIZARD: if (dlg_wizard(g.main)) { apply_session_settings(); persist(); } break;
    case ID_TOOLS_DIAG: dlg_diagnostics(g.main); break;
    case ID_TOOLS_STATS: dlg_stats(g.main); break;
    case ID_TOOLS_DATAFOLDER: open_path(app_data_dir().wstring()); break;
    case ID_HELP_ABOUT: dlg_about(g.main); break;
    case ID_HELP_GITHUB: open_path(kProjectUrl); break;
    case ID_HELP_RELEASES: open_path(kReleasesUrl); break;
    case ID_HELP_REPORT: report_problem(g.main); break;
    case ID_T_START: start_selected(false); break;
    case ID_T_FORCESTART: start_selected(true); break;
    case ID_T_PAUSE: for_selected([](int id) { g.engine.pause(id, true); }); break;
    case ID_T_STARTALL: for (int id : g.engine.ids()) g.engine.pause(id, false); refresh_now(); break;
    case ID_T_PAUSEALL: for (int id : g.engine.ids()) g.engine.pause(id, true); refresh_now(); break;
    case ID_T_REMOVE: remove_selected(false); break;
    case ID_T_DELETE: remove_selected(true); break;
    case ID_T_COPYMAGNET: copy_magnet(); break;
    case ID_T_OPENFOLDER: open_selected_folder(); break;
    case ID_T_MOVE: move_selected(); break;
    case ID_T_RATIO: {
        // With torrents selected: their own limit. Without a selection the button used to
        // do nothing at all: open the global ratio settings instead.
        auto ids = selected_ids();
        if (ids.empty()) { if (dlg_preferences(g.main, PrefQueue)) refresh_now(); break; }
        if (dlg_ratio(g.main, ids)) { persist(); apply_ratio_rules(); refresh_now(); }
        break;
    }
    case ID_T_LIMITS: {
        auto ids = selected_ids();
        if (ids.empty()) break;
        Row const* r = row_by_id(ids[0]);
        int down = r ? r->v.down_limit / 1024 : 0, up = r ? r->v.up_limit / 1024 : 0;
        if (dlg_limits(g.main, down, up)) for (int id : ids) g.engine.set_torrent_limits(id, down, up);
        break;
    }
    case ID_T_SUPERSEED:
        for (int id : selected_ids()) {
            Row const* r = row_by_id(id);
            if (!r) continue;
            std::string err;
            if (!g.engine.super_seed(id, !r->v.super_seeding, err) && !err.empty()) MessageBoxW(g.main, widen(err).c_str(), L"Super-seeding", MB_ICONINFORMATION);
        }
        refresh_now();
        break;
    case ID_T_QTOP: queue_selected(2); break;
    case ID_T_QUP: queue_selected(0); break;
    case ID_T_QDOWN: queue_selected(1); break;
    case ID_T_QBOTTOM: queue_selected(3); break;
    case ID_T_REANNOUNCE: case ID_TR_REANNOUNCE: for_selected([](int id) { g.engine.reannounce(id); }); log_line(L"Riannuncio richiesto."); break;
    case ID_T_RECHECK:
        if (!selected_ids().empty() && MessageBoxW(g.main, L"Verificare di nuovo i file dei torrent selezionati?", L"SeedFlow", MB_ICONQUESTION | MB_YESNO) == IDYES)
            for_selected([](int id) { g.engine.recheck(id); });
        break;
    case ID_T_SELECTALL: ListView_SetItemState(g.list, -1, LVIS_SELECTED, LVIS_SELECTED); break;
    case ID_TR_ADD: tracker_add(); break;
    case ID_TR_REMOVE: tracker_remove(); break;
    case ID_TR_COPY: {
        std::wstring all;
        for (auto const& u : selected_tracker_urls()) { if (!all.empty()) all += L"\r\n"; all += u; }
        if (!all.empty()) copy_to_clipboard(g.main, all);
        break;
    }
    case ID_F_SKIP: set_file_priority(0); break;
    case ID_F_LOW: set_file_priority(1); break;
    case ID_F_NORMAL: set_file_priority(4); break;
    case ID_F_HIGH: set_file_priority(7); break;
    case ID_F_OPEN: open_selected_file(); break;
    case ID_TRAY_OPEN: restore_from_tray(); break;
    default: break;
    }
}


} // namespace sf
