// SeedFlow - control helpers shared by the dialog modules (dialogs.cpp, dlg_*.cpp).
#pragma once
#include "app.hpp"
#include "version.h"
#include "icons.hpp"
#include "resource.h"
#include "util.hpp"
#include "tuning.hpp"
#include "creator.hpp"
#include "file_io.hpp"
#include "paint.hpp"
#include <shobjidl.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <cmath>
#include <map>

namespace fs = std::filesystem;

namespace sf {

std::wstring get_text(HWND dlg, int id);
void set_text(HWND dlg, int id, std::wstring const& s);
void set_int(HWND dlg, int id, long long v);
bool get_int(HWND dlg, int id, long long lo, long long hi, long long& out, wchar_t const* what);
void check(HWND dlg, int id, bool on);
bool checked(HWND dlg, int id);
void combo_add(HWND dlg, int id, wchar_t const* text);
void combo_sel(HWND dlg, int id, int index);
int combo_get(HWND dlg, int id);
void set_mono(HWND dlg, int id);
bool pick_folder(HWND owner, std::wstring& folder);
std::wstring crlf(std::wstring const& s);
void fill_ratio_actions(HWND dlg, int id, bool with_global);


} // namespace sf
