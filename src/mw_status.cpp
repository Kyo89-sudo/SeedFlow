// SeedFlow - main window, status bar panes, network indicator and notification-area icon.
#include "mw_internal.hpp"

namespace sf {

// ------------------------------------------------------------------ status bar / tray
// Panes: 0 network, 1 DHT, 2 download speed, 3 upload speed, 4 totals, 5 RAM.
// Each can be hidden from Preferences > General (settings.status_panes, one bit per pane);
// the status bar parts are the visible panes in this order.
static void tray_update_tip(std::int64_t down, std::int64_t up);
static std::array<std::wstring, 6> status_texts;   // per pane
static void fit_status_panes();
bool pane_shown(int pane) { return (g.settings.status_panes >> pane) & 1; }
int pane_count(int mask) { int n = 0; for (int p = 0; p < 6; ++p) n += (mask >> p) & 1; return n; }
static int status_part(int pane) {                 // part index of a pane, -1 when hidden
    if (pane < 0 || pane > 5 || !pane_shown(pane)) return -1;
    int part = 0;
    for (int p = 0; p < pane; ++p) part += pane_shown(p);
    return part;
}
int status_pane_at(int part) {
    for (int p = 0; p < 6; ++p) if (pane_shown(p) && part-- == 0) return p;
    return -1;
}
int status_height() {
    // the style bit, not IsWindowVisible: the main window may be hidden in the tray
    if (!g.status || !(GetWindowLongW(g.status, GWL_STYLE) & WS_VISIBLE)) return 0;
    RECT sr; GetWindowRect(g.status, &sr);
    return sr.bottom - sr.top;
}
void set_pane_text(int pane, std::wstring const& text, std::wstring const* tip) {
    int const part = status_part(pane);
    if (part < 0) return;
    SendMessageW(g.status, SB_SETTEXTW, part, reinterpret_cast<LPARAM>(text.c_str()));
    if (tip) SendMessageW(g.status, SB_SETTIPTEXTW, part, reinterpret_cast<LPARAM>(tip->c_str()));
}
void update_status(std::int64_t down, std::int64_t up) {
    std::wstring dht = L"DHT: " + (g.settings.dht ? fmt_int(g.engine.counters().dht_nodes) + L" nodi" : std::wstring(L"disattivato"));
    auto limit = [](int kib) { return kib ? L" [max " + fmt_speed(static_cast<std::int64_t>(kib) * 1024) + L"]" : std::wstring(); };
    std::wstring d = L"Velocità download: " + fmt_speed0(down) + limit(g.settings.down_kib);
    std::wstring u = L"Velocità upload: " + fmt_speed0(up) + limit(g.settings.up_kib);
    std::wstring totals = L"Totale scaricati " + fmt_bytes(g.settings.stats.downloaded) + L"  caricati " + fmt_bytes(g.settings.stats.uploaded) +
        L"  ratio " + fmt_ratio(effective_ratio(g.settings.stats.downloaded, g.settings.stats.uploaded, 0), g.settings.stats.downloaded || g.settings.stats.uploaded);
    auto mem = memory_usage();
    std::wstring ram = L"RAM " + fmt_bytes(static_cast<std::int64_t>(mem.working_set));
    status_texts = {g.net_text, dht, d, u, totals, ram};
    fit_status_panes();   // applies a change of the visible panes first
    for (int pane = 1; pane < 6; ++pane) set_pane_text(pane, status_texts[pane], &status_texts[pane]);
    tray_update_tip(down, up);
}
// Network pane text, icon and tooltip (also re-applied after the visible panes change).
static void show_network_pane() {
    int const part = status_part(0);
    if (part < 0) return;
    SendMessageW(g.status, SB_SETICON, part, reinterpret_cast<LPARAM>(g.net_icon));
    SendMessageW(g.status, SB_SETTEXTW, part, reinterpret_cast<LPARAM>(g.net_text.c_str()));
    SendMessageW(g.status, SB_SETTIPTEXTW, part, reinterpret_cast<LPARAM>(g.net_tip.c_str()));
}
void update_network_indicator() {
    auto n = g.engine.network();
    std::wstring text, tip;
    NetState st = evaluate_network(n, g.port_check, text, tip);
    if (st != g.net_state || g.net_icon == nullptr || text != g.net_text) {
        COLORREF color = st == NetState::Open ? RGB(46, 125, 50) : st == NetState::Firewalled ? RGB(239, 108, 0)
                       : st == NetState::Starting ? RGB(120, 144, 156) : RGB(198, 40, 40);
        HICON old = g.net_icon;
        g.net_icon = icons::make_icon(icons::IcGlobe, scale(16), color);
        g.net_state = st;
        g.net_text = text;
        g.net_tip = tip;
        show_network_pane();
        if (old) DestroyIcon(old);
    } else if (tip != g.net_tip) {
        g.net_tip = tip;
        int const part = status_part(0);
        if (part >= 0) SendMessageW(g.status, SB_SETTIPTEXTW, part, reinterpret_cast<LPARAM>(g.net_tip.c_str()));
    }
}
// Status bar parts sized from the text they show (need[i] = text width + padding).
// Every part gets what it needs; `flex` takes the spare room. When the window is too
// narrow, `shrink_first` gives up to half of its width first, then all parts shrink
// proportionally. Returns the right edges for SB_SETPARTS (the last one is -1).
std::vector<int> status_part_edges(int width, std::vector<int> const& need, int flex, int shrink_first) {
    int const available = std::max(0, width);
    std::vector<int> w = need;
    int const n = static_cast<int>(w.size());
    if (n == 0) return {};
    int total = 0;
    for (int v : w) total += v;
    if (total > available && shrink_first >= 0 && shrink_first < n) {
        int const cut = std::min(total - available, w[static_cast<std::size_t>(shrink_first)] / 2);
        w[static_cast<std::size_t>(shrink_first)] -= cut; total -= cut;
    }
    if (total > available && total > 0) {
        for (auto& v : w) v = MulDiv(v, available, total);
        total = 0;
        for (int v : w) total += v;
    }
    if (flex >= 0 && flex < n) w[static_cast<std::size_t>(flex)] += std::max(0, available - total);
    std::vector<int> edges(w.size());
    int x = 0;
    for (int i = 0; i + 1 < n; ++i) { x += w[static_cast<std::size_t>(i)]; edges[static_cast<std::size_t>(i)] = std::min(x, available); }
    edges.back() = -1;
    return edges;
}
void layout_status() {
    if (!g.status || status_need.empty()) return;
    RECT rc; GetClientRect(g.main, &rc);
    int const net = status_part(0), totals = status_part(4);
    auto const edges = status_part_edges(rc.right, status_need, net >= 0 ? net : static_cast<int>(status_need.size()) - 1, totals);
    SendMessageW(g.status, SB_SETPARTS, edges.size(), reinterpret_cast<LPARAM>(edges.data()));
}
// Measures the pane texts with the status bar font; relayouts only when a part needs
// more room or could give back a noticeable amount (avoids flicker every second).
static void fit_status_panes() {
    if (!g.status) return;
    int const mask = g.settings.status_panes & 0x3F;
    if (mask != status_mask) {                       // panes shown or hidden from the preferences
        bool const was_visible = status_mask != 0;
        status_mask = mask;
        status_need.clear();
        for (int i = 0; i < 6; ++i) SendMessageW(g.status, SB_SETICON, i, 0);
        ShowWindow(g.status, mask ? SW_SHOWNA : SW_HIDE);
        if (mask) {
            int const parts = pane_count(mask);
            std::vector<int> edges(static_cast<std::size_t>(parts), -1);
            SendMessageW(g.status, SB_SETPARTS, edges.size(), reinterpret_cast<LPARAM>(edges.data()));
            show_network_pane();
        }
        if (was_visible != (mask != 0) && g.main) layout();
    }
    if (!mask) return;
    HDC dc = GetDC(g.status);
    HGDIOBJ old = SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(g.status, WM_GETFONT, 0, 0)));
    std::vector<int> need;
    int const last = status_pane_at(pane_count(mask) - 1);
    for (int pane = 0; pane < 6; ++pane) {
        if (!pane_shown(pane)) continue;
        SIZE sz{};
        auto const& text = status_texts[static_cast<std::size_t>(pane)];
        GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &sz);
        need.push_back(sz.cx + scale(14) + (pane == 0 ? scale(22) : 0) + (pane == last ? scale(18) : 0));   // icon / size grip
    }
    SelectObject(dc, old);
    ReleaseDC(g.status, dc);
    bool relayout = need.size() != status_need.size();
    for (std::size_t i = 0; !relayout && i < need.size(); ++i)
        if (need[i] > status_need[i] || status_need[i] - need[i] > scale(40)) relayout = true;
    if (relayout) { status_need = need; layout_status(); }
}

static NOTIFYICONDATAW tray_data() {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g.main;
    nid.uID = 1;
    nid.uVersion = NOTIFYICON_VERSION_4;
    return nid;
}
void tray_add() {
    if (g.tray_visible) return;
    auto nid = tray_data();
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = g.app_icon_small;
    wcscpy_s(nid.szTip, L"SeedFlow");
    if (Shell_NotifyIconW(NIM_ADD, &nid)) {
        Shell_NotifyIconW(NIM_SETVERSION, &nid);
        g.tray_visible = true;
    }
}
void tray_remove() {
    if (!g.tray_visible) return;
    auto nid = tray_data();
    Shell_NotifyIconW(NIM_DELETE, &nid);
    g.tray_visible = false;
}
static void tray_update_tip(std::int64_t down, std::int64_t up) {
    if (!g.tray_visible) return;
    auto nid = tray_data();
    nid.uFlags = NIF_TIP | NIF_SHOWTIP;
    std::wstring tip = L"SeedFlow — " + g.net_text + L"\nDownload " + fmt_speed0(down) + L"   Upload " + fmt_speed0(up);
    wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}
void hide_to_tray() {
    tray_add();
    if (!g.tray_visible) return; // never hide without an icon to come back
    ShowWindow(g.main, SW_HIDE);
    g.hidden = true;
    if (g.settings.trim_when_hidden) trim_working_set();
}
void restore_from_tray() {
    ShowWindow(g.main, SW_SHOW);
    if (IsIconic(g.main)) ShowWindow(g.main, SW_RESTORE);
    SetForegroundWindow(g.main);
    g.hidden = false;
    if (!g.settings.close_to_tray && !g.settings.minimize_to_tray) tray_remove();
    refresh_now();
}


} // namespace sf
