// SeedFlow - main window (native Win32): shared helpers, filters and sorting, refresh,
// notifications, window procedure and startup. The other parts are in mw_*.cpp.
#include "mw_internal.hpp"

namespace sf {

App g;
static wchar_t const* const kClass = L"SeedFlowMainWindow";

int scale(int px) { return MulDiv(px, static_cast<int>(g.dpi), 96); }

// ------------------------------------------------------------------ helpers
void log_line(std::wstring const& text) {
    if (!g.log) return;
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t stamp[32];
    swprintf(stamp, 32, L"[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);
    std::wstring line = stamp + text + L"\r\n";
    int len = GetWindowTextLengthW(g.log);
    if (len > 120000) { // keep the log bounded
        SendMessageW(g.log, EM_SETSEL, 0, len / 2);
        SendMessageW(g.log, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(L""));
        len = GetWindowTextLengthW(g.log);
    }
    SendMessageW(g.log, EM_SETSEL, len, len);
    SendMessageW(g.log, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(line.c_str()));
}
void persist() {
    std::string err;
    if (!save_settings(g.settings, err)) log_line(L"Salvataggio impostazioni non riuscito: " + widen(err));
}
std::string download_dir() {
    if (!g.settings.download_dir.empty()) return g.settings.download_dir;
    return narrow(default_download_dir().wstring());
}
TorrentMeta& meta_for(std::string const& hash) {
    auto it = g.settings.torrents.find(hash);
    if (it == g.settings.torrents.end()) {
        TorrentMeta m;
        m.added = static_cast<std::int64_t>(std::time(nullptr));
        it = g.settings.torrents.emplace(hash, m).first;
    }
    return it->second;
}
bool ratio_target(TorrentMeta const& m, double& limit, int& action) {
    if (m.ratio_mode == RatioNone) return false;
    if (m.ratio_mode == RatioCustom) {
        if (m.ratio_limit <= 0) return false;
        limit = m.ratio_limit;
    } else {
        if (g.settings.global_ratio <= 0) return false;
        limit = g.settings.global_ratio;
    }
    action = std::clamp(m.ratio_action >= 0 ? m.ratio_action : g.settings.global_ratio_action, 0, 3);
    return true;
}
Row const* row_by_id(int id) {
    for (auto const& r : g.rows) if (r.v.id == id) return &r;
    return nullptr;
}
std::vector<int> selected_ids() {
    std::vector<int> ids;
    int i = -1;
    while ((i = ListView_GetNextItem(g.list, i, LVNI_SELECTED)) >= 0)
        if (i < static_cast<int>(g.visible.size())) ids.push_back(g.rows[static_cast<std::size_t>(g.visible[static_cast<std::size_t>(i)])].v.id);
    return ids;
}
std::wstring tr_status(int s) {
    switch (s) {
        case 1: return L"Funzionante";
        case 2: return L"Aggiornamento…";
        case 3: return L"Errore";
        case 4: return L"Disabilitato";
        case 5: return L"Di riserva";
        default: return L"Non contattato";
    }
}

// State descriptions (icon indices: StateIcon in mw_internal.hpp).
static void describe(TorrentView const& v, Row& r) {
    using namespace paint;
    auto set = [&](wchar_t const* t, int icon, COLORREF c) { r.state = t; r.state_icon = icon; r.color = c; };
    bool checking = v.state == 1 || v.state == 7;
    if (v.has_error) return set(L"Errore", SiError, kRed);
    if (v.moving) return set(L"Spostamento", SiMove, kPurple);
    if (checking && v.paused && v.auto_managed) return set(L"In coda per verifica", SiCheck, kOrange);
    if (v.paused && !v.auto_managed) return set(checking ? L"Verifica in pausa" : L"In pausa", SiPause, kGray);
    if (v.paused) return set(v.seeding || v.progress >= 1 ? L"In coda (seed)" : L"In coda", SiQueued, kGray);
    switch (v.state) {
        case 1: return set(L"Verifica", SiCheck, kOrange);
        case 2: return set(L"Metadati", SiMeta, kBlue);
        case 3: return set(L"Download", SiDownload, kBlue);
        case 4: return set(L"Completato", SiDone, kGreen);
        case 5: return set(v.super_seeding ? L"Super-seeding" : L"Seeding", SiSeed, kGreen);
        case 7: return set(L"Verifica ripristino", SiCheck, kOrange);
        default: return set(v.seeding ? L"Seeding" : L"Attivo", SiSeed, kGreen);
    }
}
BarLook bar_look(Row const& r) {
    auto const& v = r.v;
    std::wstring pct = fmt_double(v.progress * 100.0, 1) + L"%";
    bool checking = v.state == 1 || v.state == 7;
    if (v.moving) return {1.0, paint::Bar::Indeterminate, L"Spostamento…", true};
    if (checking && !v.has_error) {
        if (v.paused) return {v.progress, paint::Bar::Striped, (v.auto_managed ? L"In coda: verifica " : L"Verifica ") + pct, false};
        if (v.state == 7) {
            if (v.progress > 0.0f && v.progress <= 1.0f)
                return {v.progress, paint::Bar::Striped, L"Verifica file/ripristino " + pct, true};
            return {0.0, paint::Bar::Indeterminate, L"Verifica file e ripristino…", true};
        }
        return {v.progress, paint::Bar::Striped, L"Verifica " + pct, true};
    }
    if (v.state == 2 && !v.paused && !v.has_error) return {0.0, paint::Bar::Indeterminate, L"Recupero metadati…", true};
    return {v.progress, paint::Bar::Solid, pct, false};
}
bool is_complete(TorrentView const& v) { return v.seeding || v.finished || v.progress >= 1.0f; }

// ------------------------------------------------------------------ filters
static bool passes(int filter, TorrentView const& v) {
    switch (filter) {
        case 1: return !is_complete(v) && !(v.paused && !v.auto_managed);
        case 2: return v.seeding && !v.paused;
        case 3: return is_complete(v);
        case 4: return v.download_rate > 1024 || v.upload_rate > 1024;
        case 5: return v.paused && !v.auto_managed;
        case 6: return v.has_error;
        default: return true;
    }
}
static void update_filter_counts() {
    int counts[7] = {};
    for (auto const& r : g.rows) for (int f = 0; f < 7; ++f) if (passes(f, r.v)) ++counts[f];
    for (int f = 0; f < 7; ++f) {
        std::wstring text = std::wstring(kFilterNames[f]) + L" (" + std::to_wstring(counts[f]) + L")";
        wchar_t buf[64];
        ListView_GetItemText(g.filters, f, 0, buf, 64);
        if (text != buf) ListView_SetItemText(g.filters, f, 0, const_cast<wchar_t*>(text.c_str()));
    }
}

// ------------------------------------------------------------------ sorting / visible rows
static std::wstring cell_text(Row const& r, int col) {
    auto const& v = r.v;
    switch (col) {
        case ColQueue: return r.number > 0 ? std::to_wstring(r.number) : L"";
        case ColName: return v.name.empty() ? L"(recupero metadati…) " + widen(v.hash) : widen(v.name);
        case ColSize: return v.has_metadata ? fmt_bytes(v.total_wanted) : L"?";
        case ColProgress: return fmt_double(v.progress * 100.0, 1) + L"%";
        case ColState: return r.state;
        case ColDown: return fmt_speed(v.download_rate);
        case ColUp: return fmt_speed(v.upload_rate);
        case ColEta: {
            if (is_complete(v) || v.paused) return L"";
            std::int64_t remaining = std::max<std::int64_t>(0, v.total_wanted - v.total_wanted_done);
            return v.download_rate > 0 ? fmt_duration(remaining / v.download_rate) : L"∞";
        }
        case ColSeeds: return std::to_wstring(v.seeds) + L" (" + std::to_wstring(std::max(0, v.list_seeds)) + L")";
        case ColPeers: return std::to_wstring(v.peers) + L" (" + std::to_wstring(std::max(0, v.list_peers)) + L")";
        case ColRatio: return fmt_ratio(r.ratio, v.all_time_download || v.all_time_upload || v.total_done);
        case ColTarget: return r.target < 0 ? L"—" : fmt_double(r.target, 2);
        case ColDownloaded: return fmt_bytes(v.all_time_download);
        case ColUploaded: return fmt_bytes(v.all_time_upload);
        case ColAdded: return fmt_date(v.added);
        case ColHealth: return paint::health(v).label;
        default: return L"";
    }
}
static bool less_by(Row const& a, Row const& b, int col) {
    auto const &x = a.v, &y = b.v;
    switch (col) {
        case ColQueue: return a.number != b.number ? a.number < b.number : x.id < y.id;
        case ColName: return _wcsicmp(widen(x.name).c_str(), widen(y.name).c_str()) < 0;
        case ColSize: return x.total_wanted < y.total_wanted;
        case ColProgress: return x.progress < y.progress;
        case ColState: return a.state < b.state;
        case ColDown: return x.download_rate < y.download_rate;
        case ColUp: return x.upload_rate < y.upload_rate;
        case ColEta: {
            auto eta = [](TorrentView const& v) { return v.download_rate > 0 ? (v.total_wanted - v.total_wanted_done) / v.download_rate : (std::int64_t(1) << 50); };
            return eta(x) < eta(y);
        }
        case ColSeeds: return x.seeds != y.seeds ? x.seeds < y.seeds : x.list_seeds < y.list_seeds;
        case ColPeers: return x.peers != y.peers ? x.peers < y.peers : x.list_peers < y.list_peers;
        case ColRatio: return a.ratio < b.ratio;
        case ColTarget: return a.target < b.target;
        case ColDownloaded: return x.all_time_download < y.all_time_download;
        case ColUploaded: return x.all_time_upload < y.all_time_upload;
        case ColAdded: return x.added < y.added;
        case ColHealth: return paint::health(x).copies < paint::health(y).copies;
        default: return x.id < y.id;
    }
}
static bool rebuilding = false;
static void rebuild_visible() {
    rebuilding = true;
    auto selected = selected_ids();
    int focused_id = detail_id();
    g.visible.clear();
    for (std::size_t i = 0; i < g.rows.size(); ++i) if (passes(g.filter, g.rows[i].v)) g.visible.push_back(static_cast<int>(i));
    std::stable_sort(g.visible.begin(), g.visible.end(), [](int a, int b) {
        auto const &ra = g.rows[static_cast<std::size_t>(a)], &rb = g.rows[static_cast<std::size_t>(b)];
        return g.sort_desc ? less_by(rb, ra, g.sort_col) : less_by(ra, rb, g.sort_col);
    });
    ListView_SetItemCountEx(g.list, static_cast<int>(g.visible.size()), LVSICF_NOSCROLL | LVSICF_NOINVALIDATEALL);
    // restore selection by id (virtual list views keep it by index)
    ListView_SetItemState(g.list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    for (std::size_t i = 0; i < g.visible.size(); ++i) {
        int id = g.rows[static_cast<std::size_t>(g.visible[i])].v.id;
        UINT state = 0;
        if (std::find(selected.begin(), selected.end(), id) != selected.end()) state |= LVIS_SELECTED;
        if (id == focused_id) state |= LVIS_FOCUSED;
        if (state) ListView_SetItemState(g.list, static_cast<int>(i), state, state);
    }
    InvalidateRect(g.list, nullptr, FALSE);
    rebuilding = false;
}

// ------------------------------------------------------------------ ratio actions
void apply_ratio_rules() {
    bool changed = false;
    for (auto const& r : g.rows) {
        auto const& v = r.v;
        if (!is_complete(v) || v.has_error) continue;
        auto& meta = meta_for(v.hash);
        double limit = 0; int action = 0;
        if (meta.ratio_done || !ratio_target(meta, limit, action) || r.ratio < limit) continue;
        std::wstring name = widen(v.name), err;
        std::string e8;
        switch (action) {
            case ActPause:
                if (!(v.paused && !v.auto_managed)) g.engine.pause(v.id, true);
                log_line(L"Ratio " + fmt_double(r.ratio, 2) + L" ≥ " + fmt_double(limit, 2) + L": in pausa → " + name);
                meta.ratio_done = true; changed = true;
                break;
            case ActSuperSeed:
                if (!v.seeding || v.paused) continue; // retry when it seeds again
                if (!v.super_seeding && !g.engine.super_seed(v.id, true, e8)) { log_line(L"Super-seeding non attivato: " + widen(e8)); }
                else log_line(L"Ratio " + fmt_double(r.ratio, 2) + L" raggiunto: Super-seeding → " + name);
                meta.ratio_done = true; changed = true;
                break;
            case ActRemove:
            case ActRemoveDelete:
                if (g.engine.remove(v.id, action == ActRemoveDelete)) {
                    log_line(L"Ratio " + fmt_double(r.ratio, 2) + L" raggiunto: " + (action == ActRemoveDelete ? L"rimosso e file cancellati → " : L"rimosso → ") + name);
                    g.settings.torrents.erase(v.hash);
                    changed = true;
                }
                break;
            default: break;
        }
    }
    if (changed) persist();
}

// ------------------------------------------------------------------ refresh
static void update_animation();
void refresh_now() {
    g.current_down = g.current_up = 0;
    if (!g.engine.running()) return;
    g.engine.poll();
    for (auto const& e : g.engine.take_events()) log_line(widen(e));

    std::vector<TorrentView> views;
    g.engine.views(views);
    std::int64_t down = 0, up = 0;
    g.rows.clear();
    g.rows.reserve(views.size());
    for (auto& v : views) {
        Row r;
        describe(v, r);
        r.ratio = effective_ratio(v.all_time_download, v.all_time_upload, v.total_done);
        auto& meta = meta_for(v.hash);
        double limit = 0; int action = 0;
        r.target = ratio_target(meta, limit, action) ? limit : -1;
        down += v.download_rate; up += v.upload_rate;
        // completion statistics: only torrents seen downloading in this session
        if (!is_complete(v) && v.state == 3) g.was_downloading.insert(v.id);
        else if (is_complete(v) && g.was_downloading.erase(v.id)) { ++g.settings.stats.completed; }
        r.v = std::move(v);
        g.rows.push_back(std::move(r));
    }
    g.current_down = down; g.current_up = up;
    // # column: queued torrents keep their libtorrent position; torrents outside the
    // queue (seeding / finished) follow, in SeedFlow's own order (moved with the arrows,
    // date added for new ones). The order is renumbered 1..n and saved with the settings.
    {
        int queued = 0;
        std::vector<Row*> rest;
        for (auto& r : g.rows) {
            if (r.v.queue_position >= 0) { r.number = r.v.queue_position + 1; queued = std::max(queued, r.number); }
            else rest.push_back(&r);
        }
        std::sort(rest.begin(), rest.end(), [](Row const* a, Row const* b) {
            int const oa = meta_for(a->v.hash).order, ob = meta_for(b->v.hash).order;
            if ((oa > 0) != (ob > 0)) return oa > 0;            // ordered ones first, new ones after
            if (oa != ob) return oa < ob;
            return a->v.added != b->v.added ? a->v.added < b->v.added : a->v.id < b->v.id; });
        int index = 0;
        for (Row* r : rest) { r->number = ++queued; meta_for(r->v.hash).order = ++index; }
    }
    apply_ratio_rules();

    // global statistics from the session payload counters (includes removed torrents)
    auto c = g.engine.counters();
    if (g.last_recv >= 0 && c.recv_payload >= g.last_recv) g.settings.stats.downloaded += c.recv_payload - g.last_recv;
    if (g.last_sent >= 0 && c.sent_payload >= g.last_sent) g.settings.stats.uploaded += c.sent_payload - g.last_sent;
    if (c.recv_payload > 0 || c.sent_payload > 0 || g.last_recv < 0) { g.last_recv = c.recv_payload; g.last_sent = c.sent_payload; }
    g.settings.stats.peak_down = std::max<std::int64_t>(g.settings.stats.peak_down, down);
    g.settings.stats.peak_up = std::max<std::int64_t>(g.settings.stats.peak_up, up);

    if (!g.hidden) {
        rebuild_visible();
        update_filter_counts();
        refresh_details(false);
    }
    if (g.ticks % 5 == 0 || g.net_icon == nullptr) update_network_indicator();
    update_status(down, up);
    update_animation();
    update_queue_buttons();
}
// Animated progress cells (verifying / metadata / moving): a 100 ms timer runs only
// while at least one visible row needs it, and repaints just those cells.
static bool general_animated() {
    int id = detail_id();
    Row const* r = id ? row_by_id(id) : nullptr;
    return r && TabCtrl_GetCurSel(g.tabs) == 0 && bar_look(*r).animated;
}
static void update_animation() {
    bool need = false;
    if (!g.hidden && !IsIconic(g.main)) {
        for (int idx : g.visible) if (bar_look(g.rows[static_cast<std::size_t>(idx)]).animated) { need = true; break; }
        need = need || general_animated();
    }
    if (need != g.anim_running) {
        if (need) SetTimer(g.main, TIMER_ANIM, 100, nullptr); else KillTimer(g.main, TIMER_ANIM);
        g.anim_running = need;
    }
}
static void on_anim_timer() {
    ++g.anim_phase;
    int top = ListView_GetTopIndex(g.list), n = ListView_GetCountPerPage(g.list) + 1;
    for (int i = top; i < top + n && i < static_cast<int>(g.visible.size()); ++i) {
        if (!bar_look(g.rows[static_cast<std::size_t>(g.visible[static_cast<std::size_t>(i)])]).animated) continue;
        RECT rc;
        if (ListView_GetSubItemRect(g.list, i, ColProgress, LVIR_BOUNDS, &rc)) InvalidateRect(g.list, &rc, FALSE);
    }
    if (general_animated()) InvalidateRect(g.general, nullptr, FALSE);
}
static void consume_port_check() {
    if (!g.port_check_job) return;
    PortCheck result;
    if (!g.port_check_job->take(result)) return;
    g.port_check_job.reset();
    g.port_check_running = false;
    if (result.port != g.settings.port) {
        log_line(L"Verifica porta ignorata: la porta è cambiata durante il controllo.");
        update_network_indicator();
        return;
    }
    g.port_check = std::move(result);
    auto const& pc = g.port_check;
    if (pc.success) log_line(L"Verifica porta online: " + std::wstring(pc.reachable ? L"APERTA" : L"CHIUSA") + L" (IP " + widen(pc.ip) + L")");
    else log_line(L"Verifica porta online non riuscita: " + widen(pc.status));
    update_network_indicator();
}
// Speed samples for the "Grafico" tab: totals every second, per torrent for the torrents
// that moved data in this session (removed torrents are dropped once a minute).
static void record_usage() {
    std::uint64_t const now = GetTickCount64();
    if (g.last_sample_ms && now > g.last_sample_ms) {
        std::uint64_t const dt = std::min<std::uint64_t>(now - g.last_sample_ms, 5000);
        g.session_down += g.current_down * static_cast<std::int64_t>(dt) / 1000;
        g.session_up += g.current_up * static_cast<std::int64_t>(dt) / 1000;
    }
    g.last_sample_ms = now;
    g.usage.add(now, g.current_down, g.current_up);
    // the selected torrent is recorded even while idle, so its graph shows a line instead of a wait message
    auto const selected = g.settings.graph_source == 1 ? selected_ids() : std::vector<int>{};
    int const selected_id = selected.empty() ? -1 : selected.front();
    for (auto const& r : g.rows) {
        auto it = g.torrent_usage.find(r.v.id);
        if (it == g.torrent_usage.end()) {
            if (r.v.download_rate <= 0 && r.v.upload_rate <= 0 && r.v.id != selected_id) continue;
            it = g.torrent_usage.emplace(r.v.id, UsageHistory{}).first;
        }
        it->second.add(now, r.v.download_rate, r.v.upload_rate);
    }
    if (g.ticks % 60 == 0)
        for (auto it = g.torrent_usage.begin(); it != g.torrent_usage.end();)
            it = row_by_id(it->first) ? std::next(it) : g.torrent_usage.erase(it);
}
GraphView current_graph_view() {
    GraphView view;
    auto const& s = g.settings;
    view.now = GetTickCount64();
    view.range = std::clamp(s.graph_range, 0, kGraphRangeCount - 1);
    view.source = std::clamp(s.graph_source, 0, 1);
    view.show_down = s.graph_flags & 1; view.show_up = s.graph_flags & 2; view.show_limits = s.graph_flags & 4;
    view.hover_x = g.graph_hover_x;
    std::uint64_t const window = kGraphRangeMs[view.range];
    if (view.source == 0) {
        view.samples = &g.usage.level(g.usage.level_for(window));
        view.current_down = g.current_down; view.current_up = g.current_up;
        view.limit_down = static_cast<std::int64_t>(s.down_kib) * 1024;
        view.limit_up = static_cast<std::int64_t>(s.up_kib) * 1024;
        view.tile3_label = L"Sessione";
        view.tile3_value = fmt_bytes(g.session_down) + L" ↓ · " + fmt_bytes(g.session_up) + L" ↑";
        view.tile3_sub = L"ratio " + fmt_ratio(g.session_down > 0 ? static_cast<double>(g.session_up) / g.session_down : 0,
                                               g.session_down > 0 || g.session_up > 0) +
                         L" · da " + fmt_duration(static_cast<std::int64_t>(g.ticks));
        return view;
    }
    auto const ids = selected_ids();
    Row const* row = ids.empty() ? nullptr : row_by_id(ids.front());
    if (!row) { view.has_selection = false; view.tile3_label = L"Torrent"; view.tile3_value = L"—"; return view; }
    auto const& tv = row->v;
    static UsageHistory const empty;
    auto it = g.torrent_usage.find(tv.id);
    UsageHistory const& h = it == g.torrent_usage.end() ? empty : it->second;
    view.samples = &h.level(h.level_for(window));
    view.current_down = tv.download_rate; view.current_up = tv.upload_rate;
    view.limit_down = tv.down_limit; view.limit_up = tv.up_limit;
    view.tile3_label = widen(tv.name);
    view.tile3_value = fmt_bytes(tv.all_time_download) + L" ↓ · " + fmt_bytes(tv.all_time_upload) + L" ↑";
    wchar_t pct[16]; swprintf(pct, 16, L"%.1f%%", tv.progress * 100.0);
    view.tile3_sub = L"ratio " + fmt_ratio(row->ratio, tv.all_time_download > 0 || tv.all_time_upload > 0) + L" · " + pct;
    return view;
}
void graph_option_clicked(int part, int index) {
    auto& s = g.settings;
    switch (part) {
        case 0: s.graph_range = std::clamp(index, 0, kGraphRangeCount - 1); break;
        case 1: s.graph_source = std::clamp(index, 0, 1); break;
        case 2: s.graph_flags ^= 1; break;
        case 3: s.graph_flags ^= 2; break;
        case 4: s.graph_flags ^= 4; break;
        default: return;
    }
    persist();
}
static void on_timer() {
    consume_port_check();
    ++g.ticks;
    ++g.settings.stats.runtime;
    refresh_now();
    record_usage();
    if (!g.hidden && current_tab() == 5) InvalidateRect(g.chart, nullptr, FALSE);
    if (g.ticks % 60 == 0) persist();
    if (g.ticks % 300 == 0) g.engine.save_modified_resume();
    if (g.hidden && g.settings.trim_when_hidden && g.ticks % 600 == 0) trim_working_set();
}

// ------------------------------------------------------------------ settings application
void apply_session_settings() {
    auto& s = g.settings;
    geoip::set_directory(s.show_peer_flags ? s.geoip_dir : std::string{});
    auto& e = g.engine;
    std::string err;
    if (!e.set_network(s.port, s.dht, s.upnp, s.natpmp, s.lsd, s.ipv6, err)) log_line(L"Rete: " + widen(err));
    if (!e.set_limits(s.down_kib, s.up_kib, s.connections, s.upload_slots)) log_line(L"Limiti non validi: valori ripristinati.");
    e.set_queue(s.active_downloads, s.active_seeds);
    e.set_encryption(s.encryption);
    e.set_preallocate(s.preallocate);
    e.set_send_client_name(s.send_client_name && !s.anonymous_mode);
    e.set_bool("anonymous_mode", s.anonymous_mode, err);
    e.set_bool("announce_to_all_trackers", s.announce_all_trackers, err);
    e.set_bool("announce_to_all_tiers", s.announce_all_tiers, err);
    for (auto const& [k, v] : s.int_settings) if (!e.set_int(k, v, err)) log_line(widen(err));
    for (auto const& [k, v] : s.bool_settings) if (!e.set_bool(k, v != 0, err)) log_line(widen(err));
}

// ------------------------------------------------------------------ notifications
// Sidebar in the macOS style: rounded tinted pill for the selection, softer one on hover.
static LRESULT on_filters_customdraw(NMLVCUSTOMDRAW* cd) {
    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
    if (cd->nmcd.dwDrawStage != CDDS_ITEMPREPAINT) return CDRF_DODEFAULT;
    int const item = static_cast<int>(cd->nmcd.dwItemSpec);
    HDC dc = cd->nmcd.hdc;
    RECT row{}, client{};
    ListView_GetItemRect(g.filters, item, &row, LVIR_BOUNDS);
    GetClientRect(g.filters, &client);
    row.left = client.left; row.right = client.right;
    HBRUSH bg = CreateSolidBrush(kSidebarBg);
    FillRect(dc, &row, bg);
    DeleteObject(bg);
    bool const selected = ListView_GetItemState(g.filters, item, LVIS_SELECTED) != 0;
    bool const hot = (cd->nmcd.uItemState & CDIS_HOT) != 0;
    RECT pill = row;
    InflateRect(&pill, -scale(6), -scale(1));
    if (selected) paint::rounded_rect(dc, pill, scale(7), paint::mix(paint::kBlue, RGB(255, 255, 255), GetFocus() == g.filters ? 0.80 : 0.87));
    else if (hot) paint::rounded_rect(dc, pill, scale(7), paint::mix(paint::kGray, kSidebarBg, 0.88));
    int const icon = scale(16), x = pill.left + scale(8);
    ImageList_Draw(g.il_filters, item, dc, x, row.top + (row.bottom - row.top - icon) / 2, ILD_TRANSPARENT);
    wchar_t text[64]{};
    ListView_GetItemText(g.filters, item, 0, text, 64);
    RECT tr{x + icon + scale(8), row.top, pill.right - scale(6), row.bottom};
    HGDIOBJ old = SelectObject(dc, selected ? g.bold : g.font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, selected ? paint::kNavy : paint::kText);
    DrawTextW(dc, text, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);
    return CDRF_SKIPDEFAULT;
}
static LRESULT on_list_customdraw(NMLVCUSTOMDRAW* cd) {
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT: return CDRF_NOTIFYITEMDRAW;
    case CDDS_ITEMPREPAINT: return CDRF_NOTIFYSUBITEMDRAW;
    case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
        int item = static_cast<int>(cd->nmcd.dwItemSpec);
        if ((cd->iSubItem != ColProgress && cd->iSubItem != ColHealth) || item >= static_cast<int>(g.visible.size())) return CDRF_DODEFAULT;
        Row const& r = g.rows[static_cast<std::size_t>(g.visible[static_cast<std::size_t>(item)])];
        RECT rc;
        ListView_GetSubItemRect(g.list, item, cd->iSubItem, LVIR_BOUNDS, &rc);
        HDC dc = cd->nmcd.hdc;
        bool selected = ListView_GetItemState(g.list, item, LVIS_SELECTED) != 0;
        // Background: window colour, then the Explorer selection/hot highlight of the whole row
        // clipped to this cell, so the custom cells blend with the themed row.
        FillRect(dc, &rc, GetSysColorBrush(COLOR_WINDOW));
        bool hot = (cd->nmcd.uItemState & CDIS_HOT) != 0;
        if (selected || hot) {
            if (!g.list_theme) g.list_theme = OpenThemeData(g.list, L"ListView");
            if (g.list_theme) {
                RECT row; ListView_GetItemRect(g.list, item, &row, LVIR_BOUNDS);
                int st = selected ? (GetFocus() == g.list ? (hot ? LISS_HOTSELECTED : LISS_SELECTED) : LISS_SELECTEDNOTFOCUS) : LISS_HOT;
                DrawThemeBackground(g.list_theme, dc, LVP_LISTITEM, st, &row, &rc);
            }
        }
        if (cd->iSubItem == ColHealth) {
            paint::health_meter(dc, rc, paint::health(r.v), g.font, selected);
            return CDRF_SKIPDEFAULT;
        }
        RECT bar = rc;
        InflateRect(&bar, -scale(3), -scale(3));
        BarLook look = bar_look(r);
        paint::progress_bar(dc, bar, look.fraction, r.color, look.kind, g.anim_phase, look.text, g.font);
        return CDRF_SKIPDEFAULT;
    }
    }
    return CDRF_DODEFAULT;
}
static std::vector<std::wstring> pending_args;   // see WM_COPYDATA
static LRESULT on_notify(NMHDR* nm) {
    if (nm->hwndFrom == ListView_GetHeader(g.list) && (nm->code == HDN_ENDTRACKW || nm->code == HDN_DIVIDERDBLCLICKW)) {
        auto const* hd = reinterpret_cast<NMHEADERW const*>(nm);
        if (hd->iItem == ColName) {
            // Resizing Nome itself: keep what the user chose (wider means horizontal scrolling).
            if (nm->code == HDN_ENDTRACKW && hd->pitem && (hd->pitem->mask & HDI_WIDTH)) {
                name_user_width = hd->pitem->cxy;
                g.settings.name_width = MulDiv(name_user_width, 96, static_cast<int>(g.dpi));   // kept across restarts
            }
            else PostMessageW(g.main, WM_APP_FITCOLUMNS, 1, 0);
            return 0;
        }
        PostMessageW(g.main, WM_APP_FITCOLUMNS, 0, 0);   // the new width is applied after this notification
        return 0;
    }
    if (nm->hwndFrom == g.list) {
        switch (nm->code) {
        case LVN_GETDISPINFOW: {
            auto* di = reinterpret_cast<NMLVDISPINFOW*>(nm);
            int i = di->item.iItem;
            if (i < 0 || i >= static_cast<int>(g.visible.size())) return 0;
            Row const& r = g.rows[static_cast<std::size_t>(g.visible[static_cast<std::size_t>(i)])];
            if (di->item.mask & LVIF_TEXT) {
                static std::wstring text;
                text = cell_text(r, di->item.iSubItem);
                if (di->item.pszText && di->item.cchTextMax > 0)
                    wcsncpy_s(di->item.pszText, static_cast<std::size_t>(di->item.cchTextMax), text.c_str(), _TRUNCATE);
            }
            if (di->item.mask & LVIF_IMAGE) di->item.iImage = r.state_icon; // column 0 = Nome
            return 0;
        }
        case NM_CUSTOMDRAW: return on_list_customdraw(reinterpret_cast<NMLVCUSTOMDRAW*>(nm));
        case LVN_COLUMNCLICK: {
            int col = reinterpret_cast<NMLISTVIEW*>(nm)->iSubItem;
            if (col == g.sort_col) g.sort_desc = !g.sort_desc; else { g.sort_col = col; g.sort_desc = col != ColQueue && col != ColName; }
            update_sort_arrow();
            rebuild_visible();
            return 0;
        }
        case LVN_ITEMCHANGED: case LVN_ODSTATECHANGED: if (!rebuilding) { refresh_details(true); update_queue_buttons(); } return 0;
        case NM_DBLCLK: open_selected_folder(); return 0;
        default: break;
        }
    } else if (nm->hwndFrom == g.filters && nm->code == NM_CUSTOMDRAW) {
        return on_filters_customdraw(reinterpret_cast<NMLVCUSTOMDRAW*>(nm));
    } else if (nm->hwndFrom == g.filters && nm->code == LVN_ITEMCHANGED) {
        auto* lv = reinterpret_cast<NMLISTVIEW*>(nm);
        if ((lv->uNewState & LVIS_SELECTED) && lv->iItem >= 0 && lv->iItem != g.filter) { g.filter = lv->iItem; rebuild_visible(); refresh_details(true); }
    } else if (nm->hwndFrom == g.tabs && nm->code == TCN_SELCHANGE) {
        show_tab(current_tab());
    } else if (nm->hwndFrom == g.status && nm->code == NM_CLICK) {
        if (status_pane_at(static_cast<int>(reinterpret_cast<NMMOUSE*>(nm)->dwItemSpec)) == 0) dlg_diagnostics(g.main);
    } else if (nm->hwndFrom == g.trackers && nm->code == NM_DBLCLK) {
        on_command(ID_TR_ADD);
    } else if (nm->hwndFrom == g.files && nm->code == NM_DBLCLK) {
        open_selected_file();
    } else if (nm->code == TTN_GETDISPINFOW) {
        auto* tt = reinterpret_cast<NMTTDISPINFOW*>(nm);
        for (auto const& b : kToolbar) if (b.cmd && static_cast<UINT_PTR>(b.cmd) == nm->idFrom) { tt->lpszText = const_cast<wchar_t*>(b.text); break; }
    }
    return 0;
}
static void show_context(HWND target, POINT pt) {
    int res = 0;
    if (target == g.list) {
        if (pt.x != -1) {
            POINT cp = pt; ScreenToClient(g.list, &cp);
            LVHITTESTINFO hit{}; hit.pt = cp;
            int i = ListView_HitTest(g.list, &hit);
            if (i >= 0 && ListView_GetItemState(g.list, i, LVIS_SELECTED) == 0) {
                ListView_SetItemState(g.list, -1, 0, LVIS_SELECTED);
                ListView_SetItemState(g.list, i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            }
        } else GetCursorPos(&pt);
        if (selected_ids().empty()) return;
        res = IDR_CTX_TORRENT;
    } else if (target == g.trackers) res = IDR_CTX_TRACKER;
    else if (target == g.files) res = IDR_CTX_FILE;
    else return;
    if (pt.x == -1) GetCursorPos(&pt);
    HMENU menu = LoadMenuW(g.inst, MAKEINTRESOURCEW(res));
    if (!menu) return;
    HMENU popup = GetSubMenu(menu, 0);
    std::size_t const bitmap_start = menu_bitmaps.size();
    decorate_menu(popup);
    if (res == IDR_CTX_TORRENT) {
        Row const* r = row_by_id(selected_ids()[0]);
        if (r) CheckMenuItem(popup, ID_T_SUPERSEED, r->v.super_seeding ? MF_CHECKED : MF_UNCHECKED);
    }
    TrackPopupMenu(popup, TPM_RIGHTBUTTON, pt.x, pt.y, 0, g.main, nullptr);
    DestroyMenu(menu);
    release_menu_bitmaps_from(bitmap_start);
}

// ------------------------------------------------------------------ window procedure
static int drag = 0; // 1 vertical splitter, 2 horizontal splitter
static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g.taskbar_created && msg != 0) { if (g.tray_visible) { g.tray_visible = false; tray_add(); } return 0; }
    switch (msg) {
    case WM_CREATE:
        g.main = hwnd;
        apply_window_style(hwnd);
        g.dpi = GetDpiForWindow(hwnd);
        paint::set_dpi(g.dpi);
        create_children(hwnd);
        DragAcceptFiles(hwnd, TRUE);
        decorate_menu(GetMenu(hwnd));
        SetTimer(hwnd, TIMER_REFRESH, 1000, nullptr);
        return 0;
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) {
            if (g.settings.minimize_to_tray) hide_to_tray();
            else if (g.settings.trim_when_hidden) trim_working_set();
            return 0;
        }
        if (g.hidden && wp != SIZE_MINIMIZED) g.hidden = false;
        layout();
        return 0;
    case WM_GETMINMAXINFO: {
        auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
        mm->ptMinTrackSize = {scale(760), scale(460)};
        return 0;
    }
    case WM_DPICHANGED: {
        g.dpi = HIWORD(wp);
        paint::set_dpi(g.dpi);
        auto* r = reinterpret_cast<RECT*>(lp);
        apply_fonts_after_dpi();
        release_menu_bitmaps_from(0);           // main-menu icons at the new size
        decorate_menu(GetMenu(hwnd));
        DrawMenuBar(hwnd);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        layout();
        return 0;
    }
    case WM_SETCURSOR: {
        POINT pt; GetCursorPos(&pt); ScreenToClient(hwnd, &pt);
        if (PtInRect(&split_v_rect, pt)) { SetCursor(LoadCursorW(nullptr, IDC_SIZEWE)); return TRUE; }
        if (PtInRect(&split_h_rect, pt)) { SetCursor(LoadCursorW(nullptr, IDC_SIZENS)); return TRUE; }
        break;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        drag = PtInRect(&split_v_rect, pt) ? 1 : PtInRect(&split_h_rect, pt) ? 2 : 0;
        if (drag) SetCapture(hwnd);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (drag && (wp & MK_LBUTTON)) {
            RECT rc; GetClientRect(hwnd, &rc);
            int const sbh = status_height();
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            if (drag == 1) g.split_left = MulDiv(std::clamp(x, scale(90), std::max(scale(90), static_cast<int>(rc.right) / 2)), 96, static_cast<int>(g.dpi));
            else g.split_bottom = MulDiv(std::max(scale(80), static_cast<int>(rc.bottom - sbh) - y), 96, static_cast<int>(g.dpi));
            layout();
        }
        return 0;
    case WM_LBUTTONUP:
        if (drag) { drag = 0; ReleaseCapture(); }
        return 0;
    case WM_ERASEBKGND: {
        RECT rc; GetClientRect(hwnd, &rc);
        HBRUSH b = CreateSolidBrush(RGB(243, 245, 248));
        FillRect(reinterpret_cast<HDC>(wp), &rc, b);
        DeleteObject(b);
        return 1;
    }
    case WM_CTLCOLORSTATIC:
        if (reinterpret_cast<HWND>(lp) == g.log) { SetBkColor(reinterpret_cast<HDC>(wp), GetSysColor(COLOR_WINDOW)); return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW)); }
        break;
    case WM_TIMER:
        if (wp == TIMER_REFRESH) on_timer();
        else if (wp == TIMER_ANIM) on_anim_timer();
        return 0;
    case WM_NOTIFY: return on_notify(reinterpret_cast<NMHDR*>(lp));
    case WM_CONTEXTMENU: show_context(reinterpret_cast<HWND>(wp), POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}); return 0;
    case WM_INITMENUPOPUP: update_menu_checks(reinterpret_cast<HMENU>(wp)); return 0;
    case WM_COMMAND: {
        int cmd = LOWORD(wp);
        // Del / Maiusc+Del / Ctrl+A act on torrents only when the torrent list has focus.
        if (HIWORD(wp) == 1 && (cmd == ID_T_REMOVE || cmd == ID_T_DELETE || cmd == ID_T_SELECTALL) && GetFocus() != g.list) return 0;
        on_command(cmd);
        return 0;
    }
    case WM_DROPFILES: {
        auto drop = reinterpret_cast<HDROP>(wp);
        UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        std::vector<std::wstring> files;
        for (UINT i = 0; i < n; ++i) {
            wchar_t path[MAX_PATH * 4];
            if (DragQueryFileW(drop, i, path, static_cast<UINT>(std::size(path)))) {
                std::wstring p = path;
                if (p.size() > 8 && _wcsicmp(p.c_str() + p.size() - 8, L".torrent") == 0) files.push_back(p);
            }
        }
        DragFinish(drop);
        if (!files.empty()) add_files(files);
        return 0;
    }
    case WM_COPYDATA: {
        // Arguments from a second instance (files / magnets opened from Explorer). They are
        // queued and handled after returning, so the sender is not blocked by our dialogs and
        // no modal loop runs inside SendMessage.
        auto* cds = reinterpret_cast<COPYDATASTRUCT*>(lp);
        if (cds && cds->dwData == 0x5346 && cds->lpData && cds->cbData <= 256 * 1024) {
            std::wstring args(static_cast<wchar_t const*>(cds->lpData), cds->cbData / sizeof(wchar_t));
            while (!args.empty() && args.back() == L'\0') args.pop_back();
            pending_args.push_back(std::move(args));
            PostMessageW(hwnd, WM_APP_ARGS, 0, 0);
        }
        return TRUE;
    }
    case WM_APP_ARGS: {
        if (pending_args.empty()) return 0;
        auto batch = std::move(pending_args);
        pending_args.clear();
        restore_from_tray();
        for (auto const& args : batch) handle_arguments(L"SeedFlow.exe " + args);
        return 0;
    }
    case WM_APP_TRAY:
        switch (LOWORD(lp)) {
        case WM_LBUTTONDBLCLK: case NIN_SELECT: case NIN_KEYSELECT: restore_from_tray(); break;
        case WM_CONTEXTMENU: case WM_RBUTTONUP: {
            POINT pt; GetCursorPos(&pt);
            HMENU menu = LoadMenuW(g.inst, MAKEINTRESOURCEW(IDR_CTX_TRAY));
            if (!menu) break;
            HMENU popup = GetSubMenu(menu, 0);
            std::size_t const bitmap_start = menu_bitmaps.size();
            decorate_menu(popup);
            update_menu_checks(popup);
            SetMenuDefaultItem(popup, ID_TRAY_OPEN, FALSE);
            SetForegroundWindow(hwnd);
            TrackPopupMenu(popup, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
            PostMessageW(hwnd, WM_NULL, 0, 0);
            DestroyMenu(menu);
            release_menu_bitmaps_from(bitmap_start);
            break;
        }
        default: break;
        }
        return 0;
    case WM_APP_FITCOLUMNS:
        if (wp == 1) {   // after a double click on the Nome divider
            name_user_width = ListView_GetColumnWidth(g.list, ColName);
            g.settings.name_width = MulDiv(name_user_width, 96, static_cast<int>(g.dpi));
        }
        fit_name_column();
        return 0;
    case WM_APP_PORTCHECK:
        consume_port_check();
        return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION:
        if (wp) {   // Windows is shutting down: the message loop may not run again
            g.exiting = true;
            persist();
            g.engine.stop(std::chrono::seconds(5));
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CLOSE:
        if (!g.exiting && g.settings.close_to_tray) { hide_to_tray(); if (g.hidden) return 0; }
        g.exiting = true;
        DestroyWindow(hwnd);
        return 0;
    case WM_THEMECHANGED:
        if (g.list_theme) { CloseThemeData(g.list_theme); g.list_theme = nullptr; }
        break;
    case WM_DESTROY: {
        if (g.list_theme) { CloseThemeData(g.list_theme); g.list_theme = nullptr; }
        g.port_check_job.reset();
        g.port_check_running = false;
        KillTimer(hwnd, TIMER_REFRESH);
        WINDOWPLACEMENT wpl{}; wpl.length = sizeof(wpl);
        if (GetWindowPlacement(hwnd, &wpl)) {
            auto& r = wpl.rcNormalPosition;
            g.settings.win_x = r.left; g.settings.win_y = r.top;
            g.settings.win_w = MulDiv(r.right - r.left, 96, static_cast<int>(g.dpi));
            g.settings.win_h = MulDiv(r.bottom - r.top, 96, static_cast<int>(g.dpi));
            g.settings.win_max = wpl.showCmd == SW_SHOWMAXIMIZED || IsZoomed(hwnd);
        }
        g.settings.split_left = g.split_left;
        g.settings.split_bottom = g.split_bottom;
        save_column_widths();
        tray_remove();
        persist();
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void start_port_check(HWND notify) {
    if (g.port_check_running || g.exiting) return;
    try {
        auto job = std::make_shared<PortCheckJob>();
        g.port_check_job = job;
        g.port_check_running = true;
        int const port = g.settings.port;
        std::thread([notify, port, job]() {
            PortCheck result;
            try { result = check_port_online(port); }
            catch (std::exception const& ex) { result.done = true; result.status = ex.what(); }
            catch (...) { result.done = true; result.status = "Errore inatteso nella verifica porta"; }
            result.port = port;
            job->complete(std::move(result));
            PostMessageW(notify, WM_APP_PORTCHECK, 0, 0);
        }).detach();
    } catch (std::exception const& ex) {
        g.port_check_job.reset();
        g.port_check_running = false;
        log_line(L"Impossibile avviare la verifica porta: " + widen(ex.what()));
    }
}

// ------------------------------------------------------------------ startup
static void first_run_defaults() {
    // Default memory profile "Bilanciato": 32 MiB write cache instead of libtorrent's 100 MiB.
    if (g.settings.perf_profile.empty() && g.settings.int_settings.empty()) {
        g.settings.int_settings = tuning::memory_profile(1);
        g.settings.perf_profile = "Bilanciato";
    }
    if (g.settings.stats.since == 0) g.settings.stats.since = static_cast<std::int64_t>(std::time(nullptr));
}

static int run(HINSTANCE inst, int show) {
    g.inst = inst;
    std::wstring cmdline = GetCommandLineW();

    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\SeedFlow.SingleInstance.1");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(kClass, nullptr);
        if (other) {
            int argc = 0;
            LPWSTR* argv = CommandLineToArgvW(cmdline.c_str(), &argc);
            std::wstring args;
            for (int i = 1; argv && i < argc; ++i) { args += L"\""; args += argv[i]; args += L"\" "; }
            if (argv) LocalFree(argv);
            COPYDATASTRUCT cds{0x5346, static_cast<DWORD>((args.size() + 1) * sizeof(wchar_t)), const_cast<wchar_t*>(args.c_str())};
            DWORD_PTR res = 0;
            SendMessageTimeoutW(other, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds), SMTO_ABORTIFHUNG, 3000, &res);
        }
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES | ICC_TAB_CLASSES | ICC_LINK_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    WSADATA wsa; WSAStartup(MAKEWORD(2, 2), &wsa);

    // settings + one-time migration from SeedFlow 0.7.x (WPF)
    bool loaded = load_settings(g.settings);
    LegacyImport legacy;
    if (!loaded && !g.settings.migrated) legacy = import_legacy(g.settings);
    first_run_defaults();
    apply_process_priority(g.settings.process_priority);
    ++g.settings.stats.launches;
    g.split_left = g.settings.split_left;
    g.split_bottom = g.settings.split_bottom;

    g.app_icon = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
    g.app_icon_small = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    g.taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    g.accel = LoadAcceleratorsW(inst, MAKEINTRESOURCEW(IDR_ACCEL));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = general_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kGeneralClass;
    RegisterClassExW(&wc);
    wc.lpfnWndProc = speed_graph_proc;
    wc.lpszClassName = kSpeedClass;
    RegisterClassExW(&wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hIcon = g.app_icon;
    wc.hIconSm = g.app_icon_small;
    wc.lpszMenuName = MAKEINTRESOURCEW(IDR_MAINMENU);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);

    int w = g.settings.win_w > 0 ? g.settings.win_w : 1280, h = g.settings.win_h > 0 ? g.settings.win_h : 740;
    HWND hwnd = CreateWindowExW(0, kClass, L"SeedFlow " SF_VERSION_WSTRING, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, w, h, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;
    // restore placement (pixel sizes stored at 96 DPI)
    if (g.settings.win_x >= 0 && g.settings.win_y >= 0) {
        RECT r{g.settings.win_x, g.settings.win_y, g.settings.win_x + scale(w), g.settings.win_y + scale(h)};
        HMONITOR mon = MonitorFromRect(&r, MONITOR_DEFAULTTONULL);
        if (mon) SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER);
    } else SetWindowPos(hwnd, nullptr, 0, 0, scale(w), scale(h), SWP_NOMOVE | SWP_NOZORDER);

    // engine
    EngineConfig cfg;
    cfg.disk_io = g.settings.disk_io;
    if (g.settings.random_port_start) {
        int const old_port = g.settings.port;
        g.settings.port = random_listen_port(old_port);
        log_line(L"Porta casuale all'avvio: " + std::to_wstring(g.settings.port) + L" (prima " + std::to_wstring(old_port) + L").");
    }
    cfg.port = g.settings.port;
    cfg.dht = g.settings.dht; cfg.pex = g.settings.pex; cfg.ipv6 = g.settings.ipv6; cfg.upnp = g.settings.upnp; cfg.natpmp = g.settings.natpmp; cfg.lsd = g.settings.lsd;
    cfg.state_dir = state_dir();
    std::string err;
    if (!g.engine.start(cfg, err)) {
        MessageBoxW(hwnd, (L"Impossibile avviare il motore libtorrent:\n\n" + widen(err)).c_str(), L"SeedFlow", MB_ICONERROR);
    } else {
        log_line(L"SeedFlow " SF_VERSION_WSTRING L" — libtorrent " + widen(Engine::libtorrent_version()) + L", I/O disco: " + widen(g.engine.disk_io_name()));
        apply_session_settings();
        std::vector<std::string> msgs;
        int n = g.engine.load_saved_torrents(state_dir(), msgs);
        if (!g.settings.migrated) {
            // previous versions stored fast resume files in %LOCALAPPDATA%\SeedFlow\Resume
            int m = g.engine.load_saved_torrents(app_data_dir() / L"Resume", msgs);
            std::string folder = legacy.folder.empty() ? download_dir() : legacy.folder;
            for (auto const& mag : legacy.magnets) { std::string e2; if (g.engine.add_magnet(mag, folder, false, e2) > 0) ++m; }
            for (auto const& tf : legacy.torrent_files) { std::string e2; if (g.engine.add_torrent_file(tf, folder, false, e2) > 0) ++m; }
            if (m > 0) log_line(L"Importati " + std::to_wstring(m) + L" torrent dalla versione precedente.");
            n += m;
            g.settings.migrated = true;
        }
        for (auto const& msg : msgs) log_line(widen(msg));
        log_line(L"Torrent ripristinati: " + std::to_wstring(n));
        for (int id : g.engine.ids()) { std::string hsh = g.engine.hash_of(id); if (!hsh.empty()) meta_for(hsh); }
        if (g.settings.auto_port_check) start_port_check(hwnd);
        persist();
    }

    bool start_hidden = cmdline.find(L"--tray") != std::wstring::npos;   // "start with Windows" (minimised)
    if (start_hidden) hide_to_tray();
    else ShowWindow(hwnd, g.settings.win_max ? SW_SHOWMAXIMIZED : show);
    UpdateWindow(hwnd);
    refresh_now();
    handle_arguments(cmdline);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (TranslateAcceleratorW(hwnd, g.accel, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    // Saves fast resume for every torrent (bounded wait) and the DHT routing table.
    g.engine.stop(std::chrono::seconds(10));
    for (HBITMAP b : menu_bitmaps) DeleteObject(b);
    WSACleanup();
    CoUninitialize();
    if (mutex) { ReleaseMutex(mutex); CloseHandle(mutex); }
    return 0;
}

} // namespace sf

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) { return sf::run(inst, show); }


