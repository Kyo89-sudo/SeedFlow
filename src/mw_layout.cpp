// SeedFlow - main window, fonts, image lists, menu icons, list columns, child windows and layout.
#include "mw_internal.hpp"

namespace sf {

// ------------------------------------------------------------------ fonts / image lists
static void create_fonts() {
    if (g.font) DeleteObject(g.font);
    if (g.bold) DeleteObject(g.bold);
    if (g.mono) DeleteObject(g.mono);
    if (g.big) DeleteObject(g.big);
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, g.dpi);
    g.font = CreateFontIndirectW(&ncm.lfMessageFont);
    LOGFONTW b = ncm.lfMessageFont; b.lfWeight = FW_SEMIBOLD;
    g.bold = CreateFontIndirectW(&b);
    LOGFONTW big = ncm.lfMessageFont; big.lfHeight = big.lfHeight * 3 / 2; big.lfWeight = FW_SEMIBOLD;
    g.big = CreateFontIndirectW(&big);
    LOGFONTW m = ncm.lfMessageFont; wcscpy_s(m.lfFaceName, L"Consolas");
    g.mono = CreateFontIndirectW(&m);
}
static void create_imagelists() {
    using namespace icons;
    for (HIMAGELIST* il : {&g.il_main_bar, &g.il_toolbar, &g.il_states, &g.il_filters, &g.il_small, &g.il_sidebar_rows})
        if (*il) { ImageList_Destroy(*il); *il = nullptr; }
    // order = toolbar image indices
    Id tb[] = {IcAdd, IcMagnet, IcPlay, IcPause, IcRemove, IcDelete, IcUp, IcDown, IcSuperseed, IcRatio, IcWizard,
               IcStats, IcDiagnostics, IcRefresh, IcCopy, IcDelete, IcPreferences, IcCreate};
    g.il_toolbar = make_imagelist(tb, static_cast<int>(std::size(tb)), scale(16));
    g.il_main_bar = make_imagelist(tb, static_cast<int>(std::size(tb)), scale(20));
    Id st[SiCount] = {IcDownload, IcUpload, IcPause, IcQueue, IcChecking, IcMagnet, IcError, IcCheck, IcMoving};
    g.il_states = make_imagelist(st, SiCount, scale(16));
    Id fl[] = {IcAll, IcDownload, IcUpload, IcCheck, IcSuperseed, IcPause, IcError};
    g.il_filters = make_imagelist(fl, static_cast<int>(std::size(fl)), scale(16));   // drawn by on_filters_customdraw
    g.il_sidebar_rows = ImageList_Create(1, scale(30), ILC_COLOR32, 1, 0);
    Id sm[] = {IcInfo, IcTracker, IcPeers, IcFile, IcLog, IcCheck, IcRefresh, IcError, IcQueue, IcRemove, IcSpeed};
    g.il_small = make_imagelist(sm, static_cast<int>(std::size(sm)), scale(16));
}

// ------------------------------------------------------------------ menu icons
void release_menu_bitmaps_from(std::size_t first) {
    while (menu_bitmaps.size() > first) {
        DeleteObject(menu_bitmaps.back());
        menu_bitmaps.pop_back();
    }
}
static void set_menu_icon(HMENU menu, UINT cmd, icons::Id id) {
    // decorate_menu() lists every command of every menu: only build bitmaps for items
    // that exist in this one (a context menu used to create ~40 bitmaps per click).
    if (GetMenuState(menu, cmd, MF_BYCOMMAND) == static_cast<UINT>(-1)) return;
    HBITMAP bmp = icons::make_menu_bitmap(id, scale(16));
    menu_bitmaps.push_back(bmp);
    MENUITEMINFOW mi{};
    mi.cbSize = sizeof(mi);
    mi.fMask = MIIM_BITMAP;
    mi.hbmpItem = bmp;
    SetMenuItemInfoW(menu, cmd, FALSE, &mi);
}
void decorate_menu(HMENU m) {
    using namespace icons;
    set_menu_icon(m, ID_FILE_OPEN, IcAdd);
    set_menu_icon(m, ID_FILE_MAGNET, IcMagnet);
    set_menu_icon(m, ID_FILE_PASTE, IcCopy);
    set_menu_icon(m, ID_FILE_CREATE, IcCreate);
    set_menu_icon(m, ID_T_STARTALL, IcPlay);
    set_menu_icon(m, ID_T_PAUSEALL, IcPause);
    set_menu_icon(m, ID_FILE_EXIT, IcExit);
    set_menu_icon(m, ID_OPT_PREFS, IcPreferences);
    set_menu_icon(m, ID_TOOLS_WIZARD, IcWizard);
    set_menu_icon(m, ID_TOOLS_DIAG, IcDiagnostics);
    set_menu_icon(m, ID_TOOLS_STATS, IcStats);
    set_menu_icon(m, ID_TOOLS_DATAFOLDER, IcFolder);
    set_menu_icon(m, ID_HELP_ABOUT, IcInfo);
    set_menu_icon(m, ID_HELP_RELEASES, IcPriority);
    set_menu_icon(m, ID_HELP_GITHUB, IcGlobe);
    set_menu_icon(m, ID_HELP_REPORT, IcError);
    set_menu_icon(m, ID_T_START, IcPlay);
    set_menu_icon(m, ID_T_FORCESTART, IcPriority);
    set_menu_icon(m, ID_T_PAUSE, IcPause);
    set_menu_icon(m, ID_T_COPYMAGNET, IcCopy);
    set_menu_icon(m, ID_T_OPENFOLDER, IcFolder);
    set_menu_icon(m, ID_T_MOVE, IcMoving);
    set_menu_icon(m, ID_T_RATIO, IcRatio);
    set_menu_icon(m, ID_T_LIMITS, IcSpeed);
    set_menu_icon(m, ID_T_SUPERSEED, IcSuperseed);
    set_menu_icon(m, ID_T_REANNOUNCE, IcRefresh);
    set_menu_icon(m, ID_T_RECHECK, IcChecking);
    set_menu_icon(m, ID_T_REMOVE, IcRemove);
    set_menu_icon(m, ID_T_DELETE, IcDelete);
    set_menu_icon(m, ID_TR_ADD, IcAdd);
    set_menu_icon(m, ID_TR_REMOVE, IcDelete);
    set_menu_icon(m, ID_TR_COPY, IcCopy);
    set_menu_icon(m, ID_TR_REANNOUNCE, IcRefresh);
    set_menu_icon(m, ID_TRAY_OPEN, IcWindow);
}
void update_menu_checks(HMENU m) {
    CheckMenuItem(m, ID_OPT_CLOSETRAY, g.settings.close_to_tray ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(m, ID_OPT_MINTRAY, g.settings.minimize_to_tray ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(m, ID_OPT_STARTPAUSED, g.settings.start_paused ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(m, ID_OPT_CONFIRMREMOVE, g.settings.confirm_remove ? MF_CHECKED : MF_UNCHECKED);
}

// ------------------------------------------------------------------ list view setup
struct ColDef { wchar_t const* title; int width; int fmt; };
static ColDef const kCols[ColCount] = {
    {L"Nome", 300, LVCFMT_LEFT}, {L"#", 44, LVCFMT_RIGHT}, {L"Dimensione", 78, LVCFMT_RIGHT},
    {L"Completato", 96, LVCFMT_LEFT}, {L"Stato", 96, LVCFMT_LEFT}, {L"↓ Velocità", 82, LVCFMT_RIGHT},
    {L"↑ Velocità", 82, LVCFMT_RIGHT}, {L"Tempo", 64, LVCFMT_RIGHT}, {L"Seed", 66, LVCFMT_RIGHT},
    {L"Peer", 66, LVCFMT_RIGHT}, {L"Ratio", 56, LVCFMT_RIGHT}, {L"Obiettivo", 70, LVCFMT_LEFT},
    {L"Scaricati", 80, LVCFMT_RIGHT}, {L"Caricati", 80, LVCFMT_RIGHT}, {L"Aggiunto", 110, LVCFMT_LEFT},
    {L"Salute", 76, LVCFMT_LEFT},
};
static void add_columns(HWND lv, std::vector<std::pair<std::wstring, int>> const& cols) {
    LVCOLUMNW c{};
    c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
    for (int i = 0; i < static_cast<int>(cols.size()); ++i) {
        c.pszText = const_cast<wchar_t*>(cols[static_cast<std::size_t>(i)].first.c_str());
        c.cx = scale(std::abs(cols[static_cast<std::size_t>(i)].second));
        c.fmt = cols[static_cast<std::size_t>(i)].second < 0 ? LVCFMT_RIGHT : LVCFMT_LEFT;
        ListView_InsertColumn(lv, i, &c);
    }
}
static HWND make_listview(HWND parent, DWORD extra_style, int id) {
    HWND lv = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | LVS_REPORT | LVS_SHOWSELALWAYS | extra_style,
        0, 0, 10, 10, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g.inst, nullptr);
    ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP | LVS_EX_HEADERDRAGDROP);
    SendMessageW(lv, CCM_SETUNICODEFORMAT, TRUE, 0);
    SetWindowTheme(lv, L"Explorer", nullptr);
    SendMessageW(lv, WM_SETFONT, reinterpret_cast<WPARAM>(g.font), TRUE);
    return lv;
}
static bool valid_column_order(std::vector<int> const& order) {
    if (order.size() != ColCount) return false;
    bool seen[ColCount]{};
    for (int column : order) {
        if (column < 0 || column >= ColCount || seen[column]) return false;
        seen[column] = true;
    }
    return true;
}
static void load_column_widths() {
    // "w0,w1,...;o0,o1,..." widths in 96-DPI pixels and column order
    std::wstring s = widen(g.settings.columns);
    auto semi = s.find(L';');
    std::wstring widths = s.substr(0, semi), order = semi == std::wstring::npos ? L"" : s.substr(semi + 1);
    int i = 0;
    std::size_t pos = 0;
    while (pos < widths.size() && i < ColCount) {
        auto comma = widths.find(L',', pos);
        long long width;
        if (parse_int(widths.substr(pos, comma - pos), width) && width > 0 && width <= 4096) {
            if (i == ColQueue) width = std::max<long long>(width, 44);   // room for "#" and the sort arrow
            ListView_SetColumnWidth(g.list, i, scale(static_cast<int>(width)));
        }
        ++i;
        if (comma == std::wstring::npos) break;
        pos = comma + 1;
    }
    std::vector<int> ord;
    pos = 0;
    while (pos < order.size()) {
        auto comma = order.find(L',', pos);
        long long column;
        if (!parse_int(order.substr(pos, comma - pos), column) || column < 0 || column >= ColCount) {
            ord.clear();
            break;
        }
        ord.push_back(static_cast<int>(column));
        if (comma == std::wstring::npos) break;
        pos = comma + 1;
    }
    if (ord.size() == ColCount - 1) {   // older settings without the Salute column: insert it after Peer
        auto it = std::find(ord.begin(), ord.end(), static_cast<int>(ColPeers));
        ord.insert(it == ord.end() ? ord.end() : it + 1, ColHealth);
    }
    if (!valid_column_order(ord)) {   // default: queue number first, then the name
        ord.clear();
        ord.push_back(ColQueue);
        ord.push_back(ColName);
        for (int c = 0; c < ColCount; ++c) if (c != ColQueue && c != ColName && c != ColHealth) {
            ord.push_back(c);
            if (c == ColPeers) ord.push_back(ColHealth);
        }
    }
    ListView_SetColumnOrderArray(g.list, ColCount, ord.data());
}
void save_column_widths() {
    std::wstring s;
    for (int i = 0; i < ColCount; ++i) {
        if (i) s += L',';
        s += std::to_wstring(MulDiv(ListView_GetColumnWidth(g.list, i), 96, static_cast<int>(g.dpi)));
    }
    int ord[ColCount];
    if (ListView_GetColumnOrderArray(g.list, ColCount, ord)) {
        s += L';';
        for (int i = 0; i < ColCount; ++i) { if (i) s += L','; s += std::to_wstring(ord[i]); }
    }
    g.settings.columns = narrow(s);
}
void update_sort_arrow() {
    HWND hdr = ListView_GetHeader(g.list);
    for (int i = 0; i < ColCount; ++i) {
        HDITEMW it{};
        it.mask = HDI_FORMAT;
        Header_GetItem(hdr, i, &it);
        it.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
        if (i == g.sort_col) it.fmt |= g.sort_desc ? HDF_SORTDOWN : HDF_SORTUP;
        Header_SetItem(hdr, i, &it);
    }
}

// ------------------------------------------------------------------ creation / layout
static void set_toolbar_padding(HWND tb, bool compact_buttons) {
    SendMessageW(tb, TB_SETPADDING, 0, MAKELPARAM(scale(compact_buttons ? 6 : 9), scale(compact_buttons ? 4 : 7)));
}
static HWND make_toolbar(HWND parent, TbButton const* buttons, int count, bool compact_buttons, HIMAGELIST images) {
    HWND tb = CreateWindowExW(0, TOOLBARCLASSNAMEW, nullptr,
        WS_CHILD | WS_VISIBLE | TBSTYLE_FLAT | TBSTYLE_LIST | TBSTYLE_TOOLTIPS | CCS_NODIVIDER | CCS_NOPARENTALIGN | CCS_NORESIZE,
        0, 0, 10, 10, parent, nullptr, g.inst, nullptr);
    SendMessageW(tb, CCM_SETUNICODEFORMAT, TRUE, 0);
    SendMessageW(tb, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    SendMessageW(tb, TB_SETEXTENDEDSTYLE, 0, TBSTYLE_EX_MIXEDBUTTONS | TBSTYLE_EX_DOUBLEBUFFER);
    SendMessageW(tb, TB_SETIMAGELIST, 0, reinterpret_cast<LPARAM>(images));
    SendMessageW(tb, WM_SETFONT, reinterpret_cast<WPARAM>(g.font), FALSE);
    std::vector<TBBUTTON> b(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        auto& t = b[static_cast<std::size_t>(i)];
        if (!buttons[i].cmd) { t.fsStyle = BTNS_SEP; continue; }
        t.iBitmap = buttons[i].image;
        t.idCommand = buttons[i].cmd;
        t.fsState = TBSTATE_ENABLED;
        t.fsStyle = static_cast<BYTE>(BTNS_BUTTON | BTNS_AUTOSIZE | (buttons[i].show_text ? BTNS_SHOWTEXT : 0));
        t.iString = reinterpret_cast<INT_PTR>(buttons[i].text);
    }
    SendMessageW(tb, TB_ADDBUTTONSW, static_cast<WPARAM>(count), reinterpret_cast<LPARAM>(b.data()));
    set_toolbar_padding(tb, compact_buttons);
    SendMessageW(tb, TB_AUTOSIZE, 0, 0);
    return tb;
}
static TbButton const kTrackerBar[] = {
    {ID_TR_ADD, 0, L"Aggiungi", true}, {ID_TR_REMOVE, 15, L"Rimuovi", true}, {ID_TR_COPY, 14, L"Copia URL", true},
    {ID_TR_REANNOUNCE, 13, L"Riannuncia ora", true},
};

static int toolbar_height(HWND tb) {
    RECT r{};
    int n = static_cast<int>(SendMessageW(tb, TB_BUTTONCOUNT, 0, 0));
    if (n > 0) SendMessageW(tb, TB_GETITEMRECT, 0, reinterpret_cast<LPARAM>(&r));
    return std::max<int>(r.bottom - r.top, scale(22)) + scale(4);
}
// The Nome column takes the width left by the other columns, so the list does not
// scroll horizontally at the default widths (space for the vertical scrollbar is kept).
// A width the user gives Nome by hand is a minimum: it only grows to fill free space.
static bool fitting_columns = false;
void fit_name_column() {
    if (!g.list || fitting_columns) return;
    RECT rc; GetWindowRect(g.list, &rc);
    int const available = (rc.right - rc.left) - GetSystemMetricsForDpi(SM_CXVSCROLL, g.dpi) - GetSystemMetricsForDpi(SM_CXEDGE, g.dpi) * 2;
    int others = 0;
    for (int c = 0; c < ColCount; ++c) if (c != ColName) others += ListView_GetColumnWidth(g.list, c);
    int const width = std::max({scale(160), name_user_width, available - others});
    if (width == ListView_GetColumnWidth(g.list, ColName)) return;
    fitting_columns = true;
    ListView_SetColumnWidth(g.list, ColName, width);
    fitting_columns = false;
}
void layout() {
    RECT rc; GetClientRect(g.main, &rc);
    int tbh = toolbar_height(g.toolbar);
    SetWindowPos(g.toolbar, nullptr, scale(2), scale(1), rc.right - scale(4), tbh, SWP_NOZORDER);
    SendMessageW(g.status, WM_SIZE, 0, 0);
    int sbh = status_height();
    layout_status();
    int top = tbh + scale(2), bottom = rc.bottom - sbh;
    int left_w = std::clamp(scale(g.split_left), scale(90), std::max(scale(90), static_cast<int>(rc.right) / 2));
    int sp = scale(5);
    int detail_h = std::clamp(scale(g.split_bottom), scale(80), std::max(scale(80), bottom - top - scale(120)));
    SetWindowPos(g.filters, nullptr, 0, top, left_w, bottom - top, SWP_NOZORDER);
    split_v_rect = {left_w, top, left_w + sp, bottom};
    int x = left_w + sp, w = rc.right - x;
    int list_h = bottom - top - detail_h - sp;
    SetWindowPos(g.list, nullptr, x, top, w, list_h, SWP_NOZORDER);
    fit_name_column();
    split_h_rect = {x, top + list_h, rc.right, top + list_h + sp};
    int ty = top + list_h + sp;
    SetWindowPos(g.tabs, nullptr, x, ty, w, detail_h, SWP_NOZORDER);
    RECT page{0, 0, w, detail_h};
    TabCtrl_AdjustRect(g.tabs, FALSE, &page);
    int px = x + page.left, py = ty + page.top, pw = page.right - page.left, ph = page.bottom - page.top;
    SetWindowPos(g.general, HWND_TOP, px, py, pw, ph, 0);
    int tbh2 = toolbar_height(g.tracker_bar);
    SetWindowPos(g.tracker_bar, HWND_TOP, px, py, pw, tbh2, 0);
    SetWindowPos(g.trackers, HWND_TOP, px, py + tbh2, pw, ph - tbh2, 0);
    SetWindowPos(g.peers, HWND_TOP, px, py, pw, ph, 0);
    SetWindowPos(g.files, HWND_TOP, px, py, pw, ph, 0);
    SetWindowPos(g.log, HWND_TOP, px, py, pw, ph, 0);
    SetWindowPos(g.chart, HWND_TOP, px, py, pw, ph, 0);
    ListView_SetColumnWidth(g.filters, 0, left_w - scale(4));
}

void create_children(HWND hwnd) {
    create_fonts();
    create_imagelists();
    g.toolbar = make_toolbar(hwnd, kToolbar, static_cast<int>(std::size(kToolbar)), false, g.il_main_bar);

    g.filters = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS,
        0, 0, 10, 10, hwnd, nullptr, g.inst, nullptr);
    ListView_SetExtendedListViewStyle(g.filters, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SetWindowTheme(g.filters, L"Explorer", nullptr);
    SendMessageW(g.filters, WM_SETFONT, reinterpret_cast<WPARAM>(g.font), FALSE);
    ListView_SetImageList(g.filters, g.il_sidebar_rows, LVSIL_SMALL);
    ListView_SetBkColor(g.filters, kSidebarBg);
    ListView_SetTextBkColor(g.filters, CLR_NONE);
    add_columns(g.filters, {{L"Filtro", 160}});
    for (int i = 0; i < 7; ++i) {
        LVITEMW it{};
        it.mask = LVIF_TEXT | LVIF_IMAGE;
        it.iItem = i;
        it.iImage = i;
        it.pszText = const_cast<wchar_t*>(kFilterNames[i]);
        ListView_InsertItem(g.filters, &it);
    }
    ListView_SetItemState(g.filters, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);

    g.list = make_listview(hwnd, LVS_OWNERDATA, 500);
    ListView_SetImageList(g.list, g.il_states, LVSIL_SMALL);
    std::vector<std::pair<std::wstring, int>> cols;
    for (auto const& c : kCols) cols.emplace_back(c.title, c.fmt == LVCFMT_RIGHT ? -c.width : c.width);
    add_columns(g.list, cols);
    load_column_widths();
    name_user_width = g.settings.name_width > 0 ? scale(g.settings.name_width) : 0;   // width chosen last time
    update_sort_arrow();

    g.tabs = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TCS_FOCUSNEVER,
        0, 0, 10, 10, hwnd, nullptr, g.inst, nullptr);
    SendMessageW(g.tabs, WM_SETFONT, reinterpret_cast<WPARAM>(g.font), FALSE);
    TabCtrl_SetImageList(g.tabs, g.il_small);
    wchar_t const* tab_names[] = {L"Generale", L"Tracker", L"Peer", L"File", L"Log", L"Grafico"};
    int tab_icons[] = {0, 1, 2, 3, 4, 10};
    for (int i = 0; i < 6; ++i) {
        TCITEMW ti{};
        ti.mask = TCIF_TEXT | TCIF_IMAGE;
        ti.pszText = const_cast<wchar_t*>(tab_names[i]);
        ti.iImage = tab_icons[i];
        TabCtrl_InsertItem(g.tabs, i, &ti);
    }
    TabCtrl_SetPadding(g.tabs, scale(6), scale(2));

    g.chart = CreateWindowExW(0, kSpeedClass, L"Grafico", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10, hwnd, nullptr, g.inst, nullptr);
    g.general = CreateWindowExW(0, kGeneralClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, nullptr, g.inst, nullptr);
    g.tracker_bar = make_toolbar(hwnd, kTrackerBar, static_cast<int>(std::size(kTrackerBar)), true, g.il_toolbar);
    g.trackers = make_listview(hwnd, 0, 501);
    ListView_SetImageList(g.trackers, g.il_small, LVSIL_SMALL);
    add_columns(g.trackers, {{L"URL", 300}, {L"Tier", -38}, {L"Stato", 100}, {L"Seed", -56}, {L"Peer", -56},
        {L"Completati", -70}, {L"Prossimo", -70}, {L"Messaggio", 260}});
    g.peers = make_listview(hwnd, LVS_SHAREIMAGELISTS, 502);   // flag image list owned by SeedFlow
    add_columns(g.peers, {{L"IP", 140}, {L"Client", 170}, {L"Flag", 50}, {L"%", -56}, {L"↓", -80}, {L"↑", -80},
        {L"Scaricati", -80}, {L"Caricati", -80}});
    g.files = make_listview(hwnd, 0, 503);
    add_columns(g.files, {{L"Percorso", 420}, {L"Dimensione", -86}, {L"Scaricati", -86}, {L"%", -60}, {L"Priorità", 100}});
    g.log = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
        0, 0, 10, 10, hwnd, nullptr, g.inst, nullptr);
    SendMessageW(g.log, WM_SETFONT, reinterpret_cast<WPARAM>(g.mono), FALSE);
    SendMessageW(g.log, EM_SETLIMITTEXT, 0, 0);

    g.status = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP | SBARS_TOOLTIPS,
        0, 0, 0, 0, hwnd, nullptr, g.inst, nullptr);
    SendMessageW(g.status, WM_SETFONT, reinterpret_cast<WPARAM>(g.font), FALSE);
    show_tab(0);
}
void apply_fonts_after_dpi() {
    create_fonts();
    icons::trim_cache();    // drop the strips decoded for the old DPI before decoding the new sizes
    create_imagelists();
    attach_peer_flags(false);   // rebuilt at the new size on the next Peer refresh
    name_user_width = g.settings.name_width > 0 ? scale(g.settings.name_width) : 0;   // rescaled to the new DPI
    status_need.clear();    // re-measure the status bar parts with the new font
    status_mask = -1;
    // hand the new image lists to the controls first: the old ones are already destroyed
    SendMessageW(g.toolbar, TB_SETIMAGELIST, 0, reinterpret_cast<LPARAM>(g.il_main_bar));
    SendMessageW(g.tracker_bar, TB_SETIMAGELIST, 0, reinterpret_cast<LPARAM>(g.il_toolbar));
    ListView_SetImageList(g.list, g.il_states, LVSIL_SMALL);
    ListView_SetImageList(g.filters, g.il_sidebar_rows, LVSIL_SMALL);
    ListView_SetImageList(g.trackers, g.il_small, LVSIL_SMALL);
    TabCtrl_SetImageList(g.tabs, g.il_small);
    for (HWND w : {g.filters, g.list, g.tabs, g.trackers, g.peers, g.files, g.status, g.toolbar, g.tracker_bar})
        SendMessageW(w, WM_SETFONT, reinterpret_cast<WPARAM>(g.font), TRUE);
    SendMessageW(g.log, WM_SETFONT, reinterpret_cast<WPARAM>(g.mono), TRUE);
    set_toolbar_padding(g.toolbar, false);
    set_toolbar_padding(g.tracker_bar, true);
    SendMessageW(g.toolbar, TB_AUTOSIZE, 0, 0);
    SendMessageW(g.tracker_bar, TB_AUTOSIZE, 0, 0);
    if (g.net_icon) { DestroyIcon(g.net_icon); g.net_icon = nullptr; }
    update_network_indicator();
}


} // namespace sf
