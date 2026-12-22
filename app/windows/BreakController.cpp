// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include "BreakController.h"

#include "BreakSignals.h"
#include "Settings.h"
#include "Strings.h"
#include "resource.h"

extern "C" {
#include "break_content.h"
#include "break_format.h"
}

#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cwchar>
#include <ctime>

namespace tmt {
namespace {

const wchar_t kTimerClass[] = L"TMTBreakTimer";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTickMs = 5000;        // working, due, snoozed, away
constexpr UINT kBreakTickMs = 1000;   // the break screen's countdown
constexpr uint64_t kSaveEveryMs = 60000;
constexpr size_t kMaxOptions = 20;

const unsigned kWorkPresets[] = {20, 25, 30, 45, 50, 60, 90};
const unsigned kLengthPresets[] = {1, 2, 3, 5, 10, 15};
const unsigned kIdlePresets[] = {2, 3, 5, 10, 15};

const wchar_t kWorkKey[] = L"break.workMinutes";
const wchar_t kBreakKey[] = L"break.breakMinutes";
const wchar_t kIdleKey[] = L"break.idleMinutes";
const wchar_t kMusicEnabledKey[] = L"break.music.enabled";
const wchar_t kMusicPathKey[] = L"break.music.path";

uint32_t MinutesToMs(DWORD minutes)
{
    return std::min<DWORD>(minutes, UINT32_MAX / BREAK_MINUTE_MS) * BREAK_MINUTE_MS;
}

std::wstring Format(unsigned id, const std::wstring &arg)
{
    wchar_t text[512];
    if (std::swprintf(text, 512, LoadStr(id).c_str(), arg.c_str()) < 0)
        return std::wstring();
    return text;
}

void ReplaceAll(std::wstring &s, const std::wstring &from, const std::wstring &to)
{
    for (size_t at = s.find(from); at != std::wstring::npos; at = s.find(from, at + to.size()))
        s.replace(at, from.size(), to);
}

// "12 min" / "1 h 5 min". The hours string carries positional %1$d / %2$d, which swprintf lacks.
std::wstring DurationText(uint64_t ms, bool round_up)
{
    unsigned hours = 0, minutes = 0;
    break_split_minutes(ms, round_up ? 1 : 0, &hours, &minutes);
    if (hours > 0) {
        std::wstring text = LoadStr(IDS_BREAK_DURATION_HOURS_MINUTES);
        ReplaceAll(text, L"%1$d", std::to_wstring(hours));
        ReplaceAll(text, L"%2$d", std::to_wstring(minutes));
        return text;
    }
    wchar_t text[64];
    std::swprintf(text, 64, LoadStr(IDS_BREAK_DURATION_MINUTES).c_str(), static_cast<int>(minutes));
    return text;
}

// The presets plus the value in use when it is not one of them, ascending.
template <size_t N>
std::vector<unsigned> Options(const unsigned (&presets)[N], unsigned current)
{
    std::vector<unsigned> v(presets, presets + N);
    if (std::find(v.begin(), v.end(), current) == v.end())
        v.push_back(current);
    std::sort(v.begin(), v.end());
    if (v.size() > kMaxOptions)
        v.resize(kMaxOptions);
    return v;
}

MenuEntry Choices(unsigned title_id, UINT base, const std::vector<unsigned> &options, unsigned current)
{
    std::vector<MenuEntry> items;
    for (size_t i = 0; i < options.size(); ++i)
        items.push_back(MenuEntry::MakeItem(base + static_cast<UINT>(i),
                                            DurationText(static_cast<uint64_t>(options[i]) * BREAK_MINUTE_MS, false),
                                            options[i] == current));
    return MenuEntry::MakeSubmenu(LoadStr(title_id), std::move(items));
}

bool IsUrl(const std::wstring &s)
{
    return s.compare(0, 7, L"http://") == 0 || s.compare(0, 8, L"https://") == 0;
}

} // namespace

BreakController::BreakController(const std::wstring &product_id)
    : store_(RegistrySubkey(product_id, TMT_IS_BETA != 0))
{
    BreakConfig config = ConfigFromStore();
    break_timer_init(&timer_, &config);
    music_enabled_ = store_.GetDword(kMusicEnabledKey, 0) != 0;
    music_path_ = store_.GetString(kMusicPathKey);
}

BreakConfig BreakController::ConfigFromStore() const
{
    BreakConfig c;
    c.work_ms = MinutesToMs(store_.GetDword(kWorkKey, 50));
    c.break_ms = MinutesToMs(store_.GetDword(kBreakKey, 5));
    c.idle_ms = MinutesToMs(store_.GetDword(kIdleKey, 5));
    return c;
}

LRESULT CALLBACK BreakController::TimerProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_TIMER && wparam == kTimerId) {
        auto *self = reinterpret_cast<BreakController *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self)
            self->Tick();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

bool BreakController::Create(ModuleHost *host, HWND window)
{
    host_ = host;
    window_ = window;
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc = {};
    wc.lpfnWndProc = TimerProc;
    wc.hInstance = instance;
    wc.lpszClassName = kTimerClass;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    timer_window_ = CreateWindowExW(0, kTimerClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
    if (!timer_window_)
        return false;
    SetWindowLongPtrW(timer_window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    screen_.SetOnEnd([this] { EndBreakFromScreen(); });
    screen_.SetOnMusic([this] { PlayMusic(); });
    nudge_.SetOnAction([this](BreakAction action) { HandleAction(action); });

    started_ = true;
    BreakStats stats;
    if (store_.LoadStats(&stats))
        break_stats_restore(&timer_, &stats, BreakToday(), static_cast<int64_t>(std::time(nullptr)));
    // The starting tick only records the clocks and the day.
    break_timer_tick(&timer_, BreakAwakeMs(), BreakContinuousMs(), BreakIdleMs(), 0, BreakToday());
    break_stats_snapshot(&timer_, static_cast<int64_t>(std::time(nullptr)), &saved_);
    last_save_awake_ms_ = BreakAwakeMs();
    ScheduleTimer();
    UpdateStatus();
    return true;
}

void BreakController::Shutdown()
{
    if (started_)
        Save();
    started_ = false;
    tinted_ = false;
    if (timer_window_) {
        KillTimer(timer_window_, kTimerId);
        DestroyWindow(timer_window_);
        timer_window_ = nullptr;
    }
    nudge_.Close();
    screen_.Close();   // also removes the kiosk hook (logoff path)
}

void BreakController::OnResume()
{
    if (!started_)
        return;
    screen_.Rebuild();
    Tick();
}

void BreakController::ScheduleTimer()
{
    UINT interval = timer_.phase == BREAK_ON_BREAK ? kBreakTickMs : kTickMs;
    if (!timer_window_ || interval == tick_ms_)
        return;
    tick_ms_ = interval;
    SetTimer(timer_window_, kTimerId, interval, nullptr);
}

void BreakController::Tick()
{
    if (!started_)
        return;
    uint64_t idle = BreakIdleMs();
    // The hold signals cost registry reads: only when the timer asks.
    unsigned hold = break_timer_needs_hold(&timer_, idle) ? BreakHoldNow() : 0;
    ApplyEvents(break_timer_tick(&timer_, BreakAwakeMs(), BreakContinuousMs(), idle, hold, BreakToday()));
}

void BreakController::ApplyEvents(unsigned ev)
{
    if (ev & BREAK_EV_PHASE)
        ScheduleTimer();
    ApplyBreakScreen();
    if (ev & (BREAK_EV_PHASE | BREAK_EV_TIER)) {
        ApplyNudges();
    } else if (nudge_.IsOpen()) {
        // The streak in the shown message moves on.
        std::wstring text = DurationText(timer_.streak_ms, false);
        if (text != nudge_text_)
            ApplyNudges();
    }
    SaveIfNeeded(ev);
    UpdateStatus();
}

void BreakController::ApplyNudges()
{
    if (timer_.tier == BREAK_TIER_BANNER || timer_.tier == BREAK_TIER_OVERLAY) {
        nudge_text_ = DurationText(timer_.streak_ms, false);
        nudge_.Show(timer_.tier == BREAK_TIER_BANNER ? BreakNudge::Kind::Banner : BreakNudge::Kind::Overlay,
                    nudge_text_);
    } else {
        nudge_.Close();
        nudge_text_.clear();
    }
}

BreakScreenState BreakController::ScreenState() const
{
    BreakScreenState s;
    s.remaining_ms = timer_.break_left_ms;
    s.elapsed_ms = timer_.break_len_ms > timer_.break_left_ms ? timer_.break_len_ms - timer_.break_left_ms : 0;
    s.tip_index = break_tip_index(timer_.day, timer_.breaks, kBreakTipCount);
    s.music_enabled = music_button_;
    return s;
}

void BreakController::ApplyBreakScreen()
{
    if (timer_.phase == BREAK_ON_BREAK) {
        if (!screen_.IsOpen())
            OpenBreakScreen();
        else
            screen_.Update(ScreenState());
    } else if (screen_.IsOpen()) {
        screen_.Close();
    }
}

void BreakController::OpenBreakScreen()
{
    const bool has_music = HasMusic();
    music_button_ = has_music && !music_enabled_;
    screen_.Show(ScreenState());
    if (has_music && music_enabled_)
        PlayMusic();
}

// End Break: closes at once, counted when it lasted long enough.
void BreakController::EndBreakFromScreen()
{
    screen_.Close();
    ApplyEvents(break_timer_end_break(&timer_));
}

void BreakController::HandleAction(BreakAction action)
{
    unsigned ev = 0;
    switch (action) {
    case BreakAction::Now: ev = break_timer_start_break(&timer_); break;
    case BreakAction::Snooze: ev = break_timer_snooze(&timer_); break;
    case BreakAction::Skip: ev = break_timer_skip(&timer_); break;
    }
    ApplyEvents(ev);
    ApplyNudges();   // an action that changed nothing must still not leave a stale nudge
}

void BreakController::SaveIfNeeded(unsigned ev)
{
    if (!started_)
        return;
    if (ev & (BREAK_EV_BREAK | BREAK_EV_DAY)) {
        Save();
        return;
    }
    if (BreakAwakeMs() - last_save_awake_ms_ < kSaveEveryMs)
        return;
    if (timer_.worked_ms == saved_.worked_ms && timer_.streak_ms == saved_.streak_ms &&
        timer_.breaks == saved_.breaks && timer_.day == saved_.day)
        return;
    Save();
}

void BreakController::Save()
{
    break_stats_snapshot(&timer_, static_cast<int64_t>(std::time(nullptr)), &saved_);
    store_.SaveStats(saved_);
    last_save_awake_ms_ = BreakAwakeMs();
}

std::wstring BreakController::HeldReason() const
{
    if (timer_.hold & BREAK_HOLD_MEETING)
        return LoadStr(IDS_BREAK_HELD_MEETING);
    if (timer_.hold & BREAK_HOLD_SHARING)
        return LoadStr(IDS_BREAK_HELD_SHARING);
    if (timer_.hold & BREAK_HOLD_FULLSCREEN)
        return LoadStr(IDS_BREAK_HELD_FULLSCREEN);
    return std::wstring();
}

std::wstring BreakController::StatusText() const
{
    switch (timer_.phase) {
    case BREAK_WORKING:
        return Format(IDS_BREAK_STATUS_NEXT, DurationText(break_timer_until_due_ms(&timer_), true));
    case BREAK_DUE: {
        std::wstring reason = HeldReason();
        return reason.empty() ? LoadStr(IDS_BREAK_STATUS_DUE) : Format(IDS_BREAK_STATUS_HELD, reason);
    }
    case BREAK_SNOOZED:
        return Format(IDS_BREAK_STATUS_SNOOZED, DurationText(break_timer_until_due_ms(&timer_), true));
    case BREAK_ON_BREAK: {
        char clock[16];
        break_format_clock(timer_.break_left_ms, clock, sizeof(clock));
        return Format(IDS_BREAK_STATUS_ON_BREAK, Utf8ToWide(clock));
    }
    case BREAK_AWAY:
        return LoadStr(IDS_BREAK_STATUS_AWAY);
    }
    return std::wstring();
}

// The tier shows as a label in the tooltip; a due break also puts an orange dot on the icon.
void BreakController::UpdateStatus()
{
    bool tinted = started_ && timer_.phase == BREAK_DUE;
    if (tinted != tinted_) {
        tinted_ = tinted;
        if (host_)
            host_->IconChanged();
    }
    std::wstring text = StatusText();
    unsigned tier_id = timer_.tier == BREAK_TIER_TINT      ? IDS_BREAK_TOOLTIP_TIER_TINT
                       : timer_.tier == BREAK_TIER_BANNER  ? IDS_BREAK_TOOLTIP_TIER_BANNER
                       : timer_.tier == BREAK_TIER_OVERLAY ? IDS_BREAK_TOOLTIP_TIER_OVERLAY
                                                           : 0;
    if (tier_id && timer_.phase != BREAK_ON_BREAK)
        text += L"\n" + LoadStr(tier_id);
    if (text == status_)
        return;
    status_ = text;
    if (host_)
        host_->TooltipChanged();
}

HICON BreakController::TrayIcon()
{
    return tinted_ && host_ ? badge_.Get(host_->BaseIcon(), RGB(255, 149, 0)) : nullptr;
}

bool BreakController::Tooltip(wchar_t *out, size_t capacity)
{
    if (!started_ || status_.empty() || capacity == 0)
        return false;
    wcsncpy_s(out, capacity, status_.c_str(), _TRUNCATE);
    return true;
}

bool BreakController::HasMusic() const
{
    if (music_path_.empty())
        return false;
    return IsUrl(music_path_) || GetFileAttributesW(music_path_.c_str()) != INVALID_FILE_ATTRIBUTES;
}

void BreakController::PlayMusic()
{
    if (!HasMusic())
        return;
    auto result = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", music_path_.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (result > 32 && music_button_) {
        music_button_ = false;
        screen_.Update(ScreenState());
    }
}

void BreakController::ChooseMusic()
{
    wchar_t file[MAX_PATH] = {};
    // Filter descriptions are the patterns themselves, so nothing needs translating.
    static const wchar_t kFilter[] =
        L"*.mp3;*.m4a;*.aac;*.wav;*.wma;*.flac;*.ogg\0*.mp3;*.m4a;*.aac;*.wav;*.wma;*.flac;*.ogg\0*.*\0*.*\0";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = window_;
    ofn.lpstrFilter = kFilter;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn))
        return;
    music_path_ = file;
    store_.SetString(kMusicPathKey, music_path_);
}

std::vector<MenuEntry> BreakController::MenuEntries()
{
    const unsigned work = timer_.cfg.work_ms / BREAK_MINUTE_MS;
    const unsigned length = timer_.cfg.break_ms / BREAK_MINUTE_MS;
    const unsigned idle = timer_.cfg.idle_ms / BREAK_MINUTE_MS;
    work_options_ = Options(kWorkPresets, work);
    length_options_ = Options(kLengthPresets, length);
    idle_options_ = Options(kIdlePresets, idle);

    const bool on_break = timer_.phase == BREAK_ON_BREAK;
    const bool due = timer_.phase == BREAK_DUE;
    const bool snoozed = timer_.phase == BREAK_SNOOZED;

    std::wstring music_name = music_path_.empty() ? LoadStr(IDS_BREAK_MUSIC_NONE)
                              : !HasMusic()       ? LoadStr(IDS_BREAK_MUSIC_MISSING)
                                                  : music_path_.substr(music_path_.find_last_of(L"\\/") + 1);

    std::vector<MenuEntry> m;
    m.push_back(MenuEntry::MakeItem(0, status_.substr(0, status_.find(L'\n')), false, true));
    m.push_back(MenuEntry::MakeItem(0, LoadStr(IDS_BREAK_TODAY_WORKED) + L": " + DurationText(timer_.worked_ms, false),
                                    false, true));
    m.push_back(MenuEntry::MakeItem(0, LoadStr(IDS_BREAK_TODAY_BREAKS) + L": " + std::to_wstring(timer_.breaks), false,
                                    true));
    m.push_back(MenuEntry::MakeSeparator());
    m.push_back(MenuEntry::MakeItem(IDM_BREAK_NOW, LoadStr(IDS_BREAK_NOW), false, on_break));
    m.push_back(MenuEntry::MakeItem(IDM_BREAK_SNOOZE, LoadStr(IDS_BREAK_ACTION_SNOOZE), false, !due));
    m.push_back(MenuEntry::MakeItem(IDM_BREAK_SKIP, LoadStr(IDS_BREAK_ACTION_SKIP), false, !(due || snoozed)));
    m.push_back(MenuEntry::MakeSeparator());
    m.push_back(Choices(IDS_BREAK_SCHEDULE_WORK, IDM_BREAK_WORK_BASE, work_options_, work));
    m.push_back(Choices(IDS_BREAK_SCHEDULE_LENGTH, IDM_BREAK_LENGTH_BASE, length_options_, length));
    m.push_back(Choices(IDS_BREAK_SCHEDULE_IDLE, IDM_BREAK_IDLE_BASE, idle_options_, idle));
    m.push_back(MenuEntry::MakeSeparator());
    m.push_back(MenuEntry::MakeItem(IDM_BREAK_MUSIC_ENABLED, LoadStr(IDS_BREAK_MUSIC_ENABLE), music_enabled_));
    m.push_back(MenuEntry::MakeItem(0, LoadStr(IDS_BREAK_MUSIC_TITLE) + L": " + music_name, false, true));
    m.push_back(MenuEntry::MakeItem(IDM_BREAK_MUSIC_CHOOSE, LoadStr(IDS_BREAK_MUSIC_CHOOSE)));
    m.push_back(MenuEntry::MakeItem(IDM_BREAK_MUSIC_CLEAR, LoadStr(IDS_BREAK_MUSIC_CLEAR), false, music_path_.empty()));
    return m;
}

void BreakController::SetMinutes(const wchar_t *name, unsigned minutes)
{
    store_.SetDword(name, minutes);
    BreakConfig config = ConfigFromStore();
    ApplyEvents(break_timer_set_config(&timer_, &config));
}

void BreakController::OnCommand(UINT id)
{
    auto pick = [id](UINT base, const std::vector<unsigned> &options) -> unsigned {
        return id >= base && id - base < options.size() ? options[id - base] : 0;
    };
    if (unsigned m = pick(IDM_BREAK_WORK_BASE, work_options_)) {
        SetMinutes(kWorkKey, m);
        return;
    }
    if (unsigned m = pick(IDM_BREAK_LENGTH_BASE, length_options_)) {
        SetMinutes(kBreakKey, m);
        return;
    }
    if (unsigned m = pick(IDM_BREAK_IDLE_BASE, idle_options_)) {
        SetMinutes(kIdleKey, m);
        return;
    }
    switch (id) {
    case IDM_BREAK_NOW: HandleAction(BreakAction::Now); break;
    case IDM_BREAK_SNOOZE: HandleAction(BreakAction::Snooze); break;
    case IDM_BREAK_SKIP: HandleAction(BreakAction::Skip); break;
    case IDM_BREAK_MUSIC_ENABLED:
        music_enabled_ = !music_enabled_;
        store_.SetDword(kMusicEnabledKey, music_enabled_ ? 1 : 0);
        break;
    case IDM_BREAK_MUSIC_CHOOSE: ChooseMusic(); break;
    case IDM_BREAK_MUSIC_CLEAR:
        music_path_.clear();
        store_.Remove(kMusicPathKey);
        break;
    default: break;
    }
}

} // namespace tmt
