// SeedFlow - state and helpers shared by the main window modules (mainwindow.cpp, mw_*.cpp).
// Internal to the GUI: dialogs and the engine use app.hpp.
#pragma once
#include "app.hpp"
#include "icons.hpp"
#include "paint.hpp"
#include "resource.h"
#include "util.hpp"
#include "tuning.hpp"
#include "version.h"
#include "geoip.hpp"
#include <shellapi.h>
#include <shobjidl.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <thread>
#include "speed_graph.hpp"

namespace fs = std::filesystem;

namespace sf {

// Icon indices into il_states.
enum StateIcon { SiDownload, SiSeed, SiPause, SiQueued, SiCheck, SiMeta, SiError, SiDone, SiMove, SiCount };
// How the progress column is drawn for a row.
struct BarLook { double fraction; paint::Bar kind; std::wstring text; bool animated; };
struct TbButton { int cmd; int image; wchar_t const* text; bool show_text; };

int scale(int px);
void log_line(std::wstring const& text);
void persist();
std::string download_dir();
TorrentMeta& meta_for(std::string const& hash);
bool ratio_target(TorrentMeta const& m, double& limit, int& action);
Row const* row_by_id(int id);
std::vector<int> selected_ids();
std::wstring tr_status(int s);
BarLook bar_look(Row const& r);
bool is_complete(TorrentView const& v);
void release_menu_bitmaps_from(std::size_t first);
void decorate_menu(HMENU m);
void update_menu_checks(HMENU m);
void save_column_widths();
void update_sort_arrow();
LRESULT CALLBACK general_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
int current_tab();
int detail_id();
void refresh_trackers(int id);
void attach_peer_flags(bool on);
void refresh_files(int id);
void refresh_details(bool force);
void show_tab(int tab);
void apply_ratio_rules();
void layout();
bool pane_shown(int pane);
int pane_count(int mask);
int status_pane_at(int part);
int status_height();
void set_pane_text(int pane, std::wstring const& text, std::wstring const* tip = nullptr);
void update_status(std::int64_t down, std::int64_t up);
void update_network_indicator();
void layout_status();
void tray_add();
void tray_remove();
void hide_to_tray();
void restore_from_tray();
void update_queue_buttons();
void refresh_now();
void add_files(std::vector<std::wstring> const& files);
void move_selected();
void add_magnets(std::vector<std::string> const& magnets, std::string const& folder, bool paused);
void handle_arguments(std::wstring const& text);
void open_torrent_dialog();
void apply_session_settings();
bool confirm_remove(std::vector<int> const& ids, bool delete_files);
void open_selected_folder();
void open_selected_file();
void on_command(int cmd);
void fit_name_column();
void create_children(HWND hwnd);
void apply_fonts_after_dpi();

inline wchar_t const* const kGeneralClass = L"SeedFlowGeneralPanel";
inline wchar_t const* const kSpeedClass = L"SeedFlowSpeedPanel";
inline std::vector<HBITMAP> menu_bitmaps;
inline std::map<HWND, std::vector<std::wstring>> lv_keys;
inline std::vector<FileView> last_files;
inline COLORREF const kSidebarBg = RGB(243, 245, 248);
inline wchar_t const* const kFilterNames[] = {L"Tutti", L"In download", L"In seeding", L"Completati", L"Attivi", L"In pausa", L"Con errori"};
inline std::vector<int> status_need;                // per visible part
inline int status_mask = -1;                        // panes currently laid out
// Main toolbar: icons only, the text is the tooltip.
inline TbButton const kToolbar[] = {
    {ID_FILE_OPEN, 0, L"Aggiungi torrent", false}, {ID_FILE_MAGNET, 1, L"Aggiungi magnet", false}, {ID_FILE_CREATE, 17, L"Crea torrent", false}, {0, -1, nullptr, false},
    {ID_T_START, 2, L"Avvia", false}, {ID_T_PAUSE, 3, L"Pausa", false}, {ID_T_REMOVE, 4, L"Rimuovi dalla lista", false},
    {ID_T_DELETE, 5, L"Rimuovi e cancella i file", false}, {0, -1, nullptr, false},
    {ID_T_QUP, 6, L"Sposta su in coda", false}, {ID_T_QDOWN, 7, L"Sposta giù in coda", false}, {0, -1, nullptr, false},
    {ID_T_SUPERSEED, 8, L"Super-seeding", false}, {ID_T_RATIO, 9, L"Limite di ratio", false}, {0, -1, nullptr, false},
    {ID_TOOLS_WIZARD, 10, L"Ottimizza le impostazioni", false}, {ID_TOOLS_STATS, 11, L"Statistiche", false}, {ID_TOOLS_DIAG, 12, L"Diagnostica di rete", false},
    {0, -1, nullptr, false}, {ID_OPT_PREFS, 16, L"Preferenze", false},
};
inline RECT split_v_rect, split_h_rect;
inline int name_user_width = 0;

} // namespace sf
