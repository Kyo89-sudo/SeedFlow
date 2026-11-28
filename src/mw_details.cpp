// SeedFlow - main window, detail panel: General page and the Tracker, Peer and File lists.
#include "mw_internal.hpp"

namespace sf {

// ------------------------------------------------------------------ general panel
static std::vector<std::pair<std::wstring, std::wstring>> general_items;
static std::wstring general_title, general_error;
static double general_progress = 0;
static COLORREF general_color = paint::kGreen;
static paint::Bar general_kind = paint::Bar::Solid;
static std::wstring general_bar_text;

LRESULT CALLBACK general_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ oldb = SelectObject(mem, bmp);
        FillRect(mem, &rc, GetSysColorBrush(COLOR_WINDOW));
        SetBkMode(mem, TRANSPARENT);
        int pad = scale(10), y = scale(8);
        HGDIOBJ oldf = SelectObject(mem, g.bold);
        SetTextColor(mem, GetSysColor(COLOR_WINDOWTEXT));
        RECT tr{pad, y, std::max(pad, static_cast<int>(rc.right) - pad - (general_items.empty() ? 0 : scale(230))), y + scale(20)};
        DrawTextW(mem, general_title.c_str(), -1, &tr, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX | DT_VCENTER);
        if (!general_items.empty()) {
            RECT pr{rc.right - pad - scale(220), y, rc.right - pad, y + scale(20)};
            SelectObject(mem, g.font);
            SetTextColor(mem, general_color);
            DrawTextW(mem, general_bar_text.c_str(), -1, &pr, DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_NOPREFIX);
            y += scale(24);
            RECT bar{pad, y, rc.right - pad, y + scale(8)};
            paint::progress_bar(mem, bar, general_progress, general_color, general_kind, g.anim_phase, L"", g.font);
            y += scale(14);
        } else y += scale(26);
        // key/value grid in three column pairs
        int cols = rc.right > scale(900) ? 3 : rc.right > scale(560) ? 2 : 1;
        int colw = (rc.right - 2 * pad) / cols;
        int keyw = scale(118), lineh = scale(19);
        for (std::size_t i = 0; i < general_items.size(); ++i) {
            int c = static_cast<int>(i % static_cast<std::size_t>(cols));
            int r = static_cast<int>(i / static_cast<std::size_t>(cols));
            int x = pad + c * colw, yy = y + r * lineh;
            SelectObject(mem, g.font);
            SetTextColor(mem, RGB(95, 107, 120));
            RECT k{x, yy, x + keyw, yy + lineh};
            DrawTextW(mem, general_items[i].first.c_str(), -1, &k, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SetTextColor(mem, GetSysColor(COLOR_WINDOWTEXT));
            RECT v{x + keyw, yy, x + colw - scale(12), yy + lineh};
            DrawTextW(mem, general_items[i].second.c_str(), -1, &v, DT_SINGLELINE | DT_PATH_ELLIPSIS | DT_NOPREFIX);
        }
        if (!general_error.empty()) {
            int rows = static_cast<int>((general_items.size() + static_cast<std::size_t>(cols) - 1) / static_cast<std::size_t>(cols));
            RECT er{pad, y + rows * lineh + scale(4), rc.right - pad, rc.bottom};
            SetTextColor(mem, RGB(198, 40, 40));
            DrawTextW(mem, general_error.c_str(), -1, &er, DT_WORDBREAK | DT_NOPREFIX);
        }
        SelectObject(mem, oldf);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldb);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SIZE: InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_CONTEXTMENU: {
        auto ids = selected_ids();
        if (ids.empty()) return 0;
        DetailsView d;
        Row const* r = row_by_id(ids[0]);
        if (!r || !g.engine.details(ids[0], d)) return 0;
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 1, L"Copia info hash");
        AppendMenuW(m, MF_STRING, 2, L"Copia percorso");
        AppendMenuW(m, MF_STRING, 3, L"Copia nome");
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (pt.x == -1) GetCursorPos(&pt);
        int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
        DestroyMenu(m);
        std::wstring text = cmd == 1 ? widen(d.hash_v1.empty() ? d.hash_v2 : d.hash_v1)
                          : cmd == 2 ? widen(r->v.save_path) : cmd == 3 ? widen(r->v.name) : L"";
        if (!text.empty()) copy_to_clipboard(g.main, text);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ------------------------------------------------------------------ detail list sync
// Updates a report list view in place: keeps selection/scroll when the keys are unchanged.
static void sync_listview(HWND lv, std::vector<std::wstring> const& keys, std::vector<std::vector<std::wstring>> const& cells,
                          std::vector<int> const& images = {}) {
    auto& old = lv_keys[lv];
    SendMessageW(lv, WM_SETREDRAW, FALSE, 0);
    if (old != keys) {
        std::set<std::wstring> selected;
        for (int i = -1; (i = ListView_GetNextItem(lv, i, LVNI_SELECTED)) >= 0;)
            if (i < static_cast<int>(old.size())) selected.insert(old[static_cast<std::size_t>(i)]);
        int top = ListView_GetTopIndex(lv);
        ListView_DeleteAllItems(lv);
        for (std::size_t i = 0; i < keys.size(); ++i) {
            LVITEMW it{};
            it.mask = LVIF_TEXT | (images.empty() ? 0 : LVIF_IMAGE);
            it.iItem = static_cast<int>(i);
            it.pszText = const_cast<wchar_t*>(cells[i][0].c_str());
            it.iImage = images.empty() ? 0 : images[i];
            ListView_InsertItem(lv, &it);
            for (std::size_t c = 1; c < cells[i].size(); ++c)
                ListView_SetItemText(lv, static_cast<int>(i), static_cast<int>(c), const_cast<wchar_t*>(cells[i][c].c_str()));
            if (selected.count(keys[i])) ListView_SetItemState(lv, static_cast<int>(i), LVIS_SELECTED, LVIS_SELECTED);
        }
        if (top > 0 && top < static_cast<int>(keys.size())) ListView_EnsureVisible(lv, std::min(static_cast<int>(keys.size()) - 1, top + ListView_GetCountPerPage(lv) - 1), FALSE);
        old = keys;
    } else {
        wchar_t buf[1024];
        for (std::size_t i = 0; i < keys.size(); ++i) {
            for (std::size_t c = 0; c < cells[i].size(); ++c) {
                ListView_GetItemText(lv, static_cast<int>(i), static_cast<int>(c), buf, 1024);
                if (cells[i][c] != buf) ListView_SetItemText(lv, static_cast<int>(i), static_cast<int>(c), const_cast<wchar_t*>(cells[i][c].c_str()));
            }
            if (!images.empty()) {
                LVITEMW it{}; it.mask = LVIF_IMAGE; it.iItem = static_cast<int>(i);
                ListView_GetItem(lv, &it);
                if (it.iImage != images[i]) { it.iImage = images[i]; ListView_SetItem(lv, &it); }
            }
        }
    }
    SendMessageW(lv, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lv, nullptr, FALSE);
}
static void clear_listview(HWND lv) { lv_keys[lv].clear(); ListView_DeleteAllItems(lv); }

int current_tab() { return TabCtrl_GetCurSel(g.tabs); }
int detail_id() {
    int i = ListView_GetNextItem(g.list, -1, LVNI_FOCUSED);
    if (i < 0 || ListView_GetItemState(g.list, i, LVIS_SELECTED) == 0) i = ListView_GetNextItem(g.list, -1, LVNI_SELECTED);
    if (i < 0 || i >= static_cast<int>(g.visible.size())) return 0;
    return g.rows[static_cast<std::size_t>(g.visible[static_cast<std::size_t>(i)])].v.id;
}

static void refresh_general(int id) {
    general_items.clear();
    general_error.clear();
    Row const* r = id ? row_by_id(id) : nullptr;
    if (!r) { general_title = L"Seleziona un torrent"; general_progress = 0; InvalidateRect(g.general, nullptr, FALSE); return; }
    auto const& v = r->v;
    DetailsView d;
    g.engine.details(id, d);
    general_title = widen(v.name);
    BarLook look = bar_look(*r);
    general_progress = look.fraction;
    general_kind = look.kind;
    general_bar_text = look.text;
    general_color = r->color;
    std::int64_t remaining = std::max<std::int64_t>(0, v.total_wanted - v.total_wanted_done);
    std::wstring eta = is_complete(v) || v.paused ? L"—" : v.download_rate > 0 ? fmt_duration(remaining / v.download_rate) : L"∞";
    auto const& meta = meta_for(v.hash);
    double limit = 0; int action = 0;
    std::wstring target = ratio_target(meta, limit, action) ? fmt_double(limit, 2) + L" → " + kRatioActionLabels[action] : L"nessuno";
    auto add = [&](wchar_t const* k, std::wstring val) { general_items.emplace_back(k, std::move(val)); };
    add(L"Stato", r->state);
    add(L"Dimensione", v.has_metadata ? fmt_bytes(v.total_wanted) : L"in attesa dei metadati");
    add(L"Tempo rimanente", eta);
    add(L"Scaricati", fmt_bytes(v.all_time_download));
    add(L"Caricati", fmt_bytes(v.all_time_upload));
    add(L"Ratio", fmt_ratio(r->ratio, v.all_time_download || v.all_time_upload || v.total_done));
    add(L"Obiettivo ratio", target);
    add(L"Velocità", L"↓ " + fmt_speed0(v.download_rate) + L"   ↑ " + fmt_speed0(v.upload_rate));
    add(L"Seed / Peer", std::to_wstring(v.seeds) + L" (" + std::to_wstring(v.list_seeds) + L") / " + std::to_wstring(v.peers) + L" (" + std::to_wstring(v.list_peers) + L")");
    auto hl = paint::health(v);
    add(L"Salute", hl.level ? std::wstring(hl.label) + L" (" + fmt_double(hl.copies, 2) + L" copie)" : std::wstring(hl.label));
    add(L"Disponibilità", v.distributed_copies >= 0 ? fmt_double(v.distributed_copies, 2) : L"—");
    add(L"Connessioni", std::to_wstring(v.connections) + L" (upload a " + std::to_wstring(d.uploads) + L")");
    add(L"Scartati", fmt_bytes(d.wasted));
    add(L"Aggiunto", fmt_date(v.added));
    add(L"Completato il", fmt_date(v.completed));
    add(L"Attivo / in seed", fmt_duration(v.active_seconds) + L" / " + fmt_duration(v.seeding_seconds));
    add(L"Pezzi", d.num_pieces ? std::to_wstring(d.pieces_have) + L" / " + std::to_wstring(d.num_pieces) + L" × " + fmt_bytes(d.piece_length) : L"—");
    add(L"Super-seeding", v.super_seeding ? L"attivo" : L"disattivato");
    add(L"Limiti", (v.down_limit ? L"↓ " + fmt_speed(v.down_limit) : std::wstring(L"↓ ∞")) + L"  " + (v.up_limit ? L"↑ " + fmt_speed(v.up_limit) : std::wstring(L"↑ ∞")));
    add(L"Tracker attuale", d.current_tracker.empty() ? L"—" : widen(d.current_tracker));
    add(L"Prossimo annuncio", d.next_announce > 0 ? fmt_duration(d.next_announce) : L"—");
    add(L"Privato", d.is_private ? L"sì (DHT/PeX/LSD disattivati)" : L"no");
    add(L"Percorso", widen(v.save_path));
    add(L"Info hash", widen(d.hash_v1.empty() ? d.hash_v2 : d.hash_v1));
    add(L"Creato da", d.creator.empty() ? L"—" : widen(d.creator) + (d.creation_date ? L", " + fmt_date(d.creation_date) : L""));
    if (!d.comment.empty()) add(L"Commento", widen(d.comment));
    if (!v.error.empty()) general_error = L"Errore: " + widen(v.error);
    InvalidateRect(g.general, nullptr, FALSE);
}
void refresh_trackers(int id) {
    if (!id) { clear_listview(g.trackers); return; }
    auto list = g.engine.trackers(id);
    std::vector<std::wstring> keys;
    std::vector<std::vector<std::wstring>> cells;
    std::vector<int> images;
    auto num = [](int v) { return v >= 0 ? fmt_int(v) : std::wstring(L"—"); };
    for (auto const& t : list) {
        keys.push_back(widen(t.url));
        cells.push_back({widen(t.url), std::to_wstring(t.tier), tr_status(t.status), num(t.seeds), num(t.peers), num(t.downloaded),
            t.next_announce >= 0 ? fmt_duration(t.next_announce) : L"",
            t.status == 5 && t.message.empty() ? std::wstring(L"Non necessario: un altro tracker risponde") : widen(t.message)});
        images.push_back(t.status == 1 ? 5 : t.status == 2 ? 6 : t.status == 3 ? 7 : t.status == 4 ? 9 : 8);
    }
    // Pseudo rows for the trackerless sources (like uTorrent/qBittorrent).
    DetailsView d;
    g.engine.details(id, d);
    auto pseudo = [&](wchar_t const* name, bool on) {
        keys.push_back(name);
        bool enabled = on && !d.is_private;
        cells.push_back({name, L"", enabled ? L"Attivo" : L"Disattivato", L"", L"", L"", L"",
            d.is_private ? L"Torrent privato" : (on ? L"" : L"Disattivato in Preferenze > BitTorrent")});
        images.push_back(enabled ? 5 : 9);
    };
    if (!list.empty() && list.front().ignored_endpoints > 0) {
        keys.push_back(L"** [indirizzi locali] **");
        cells.push_back({L"** [indirizzi locali] **", L"", L"Ignorati", L"", L"", L"", L"",
            std::to_wstring(list.front().ignored_endpoints) + L" indirizzi locali (adattatori virtuali, VPN o IPv6 senza connettivit\u00E0) non ricevono risposta dai tracker: non sono considerati errori."});
        images.push_back(9);
    }
    pseudo(L"** [DHT] **", g.settings.dht);
    pseudo(L"** [PeX] **", g.engine.network().pex);
    pseudo(L"** [LSD] **", g.settings.lsd);
    sync_listview(g.trackers, keys, cells, images);
}
// Attaches the flag image list to the Peer list while the option is on; detaching frees it.
static HIMAGELIST peer_images = nullptr;
void attach_peer_flags(bool on) {
    if (on && !g.il_flags) g.il_flags = icons::make_flag_imagelist(scale(16));
    HIMAGELIST const want = on ? g.il_flags : nullptr;
    if (want != peer_images) {
        ListView_SetImageList(g.peers, want, LVSIL_SMALL);
        peer_images = want;
        lv_keys[g.peers].clear();   // reinsert the rows so the IP column gains or loses the flag slot
    }
    if (!on && g.il_flags) { ImageList_Destroy(g.il_flags); g.il_flags = nullptr; }
}
static void refresh_peers(int id) {
    attach_peer_flags(g.settings.show_peer_flags);
    if (!id) { clear_listview(g.peers); return; }
    auto list = g.engine.peers(id);
    bool const flags_ready = g.settings.show_peer_flags && !list.empty() && geoip::prepare_peer_flags();
    std::sort(list.begin(), list.end(), [](PeerView const& a, PeerView const& b) { return a.down + a.up > b.down + b.up; });
    std::vector<std::wstring> keys;
    std::vector<std::vector<std::wstring>> cells;
    std::vector<int> images;   // flag index per peer; I_IMAGENONE when unknown or still loading
    for (auto const& p : list) {
        std::wstring flags = std::wstring(p.incoming ? L"I" : L"O") + (p.encrypted ? L"E" : L"") + (p.utp ? L"P" : L"") + (p.seed ? L"S" : L"");
        keys.push_back(widen(p.address) + L":" + std::to_wstring(p.port));
        if (peer_images) {
            int const flag = flags_ready ? icons::flag_index(geoip::peer_country(p.address)) : -1;
            images.push_back(flag >= 0 ? flag : I_IMAGENONE);   // never -1: that is I_IMAGECALLBACK
        }
        cells.push_back({widen(p.address), widen(p.client), flags, fmt_double(p.progress * 100, 1) + L"%",
            fmt_speed(p.down), fmt_speed(p.up), fmt_bytes(p.total_down), fmt_bytes(p.total_up)});
    }
    sync_listview(g.peers, keys, cells, images);
}
static wchar_t const* prio_label(int p) { return p == 0 ? L"Non scaricare" : p <= 1 ? L"Bassa" : p >= 7 ? L"Alta" : L"Normale"; }
void refresh_files(int id) {
    if (!id) { clear_listview(g.files); last_files.clear(); return; }
    last_files = g.engine.files(id);
    std::vector<std::wstring> keys;
    std::vector<std::vector<std::wstring>> cells;
    for (auto const& f : last_files) {
        keys.push_back(std::to_wstring(f.index));
        double pct = f.size > 0 ? 100.0 * static_cast<double>(f.done) / static_cast<double>(f.size) : 100.0;
        cells.push_back({widen(f.path), fmt_bytes(f.size), fmt_bytes(f.done), fmt_double(pct, 1) + L"%", prio_label(f.priority)});
    }
    sync_listview(g.files, keys, cells);
}
static int shown_detail_id = -1;
void refresh_details(bool force) {
    int id = detail_id();
    bool changed = id != shown_detail_id;
    shown_detail_id = id;
    switch (current_tab()) {
        case 0: refresh_general(id); break;
        case 1: if (force || changed || g.ticks % 2 == 0) refresh_trackers(id); break;
        case 2: if (force || changed || g.ticks % 2 == 0) refresh_peers(id); break;
        case 3: if (force || changed || g.ticks % 3 == 0) refresh_files(id); break;
        case 5: InvalidateRect(g.chart, nullptr, FALSE); break;
        default: break;
    }
}
void show_tab(int tab) {
    ShowWindow(g.general, tab == 0 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.tracker_bar, tab == 1 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.trackers, tab == 1 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.peers, tab == 2 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.files, tab == 3 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.log, tab == 4 ? SW_SHOW : SW_HIDE);
    ShowWindow(g.chart, tab == 5 ? SW_SHOW : SW_HIDE);
    refresh_details(true);
}


} // namespace sf
