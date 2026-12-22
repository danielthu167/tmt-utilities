// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#include <winsock2.h>   // before <windows.h>: <iphlpapi.h> needs the Winsock 2 types
#include <ws2tcpip.h>

#include "PulseController.h"

#include "Settings.h"
#include "Strings.h"
#include "resource.h"

extern "C" {
#include "format.h"
#include "hub_catalog.h"
#include "pulse_netapps.h"
#include "pulse_netinfo.h"
#include "pulse_platform.h"
#include "pulse_procs.h"
#include "pulse_publicip.h"
#include "tmt_version.h"
#include "tray_text.h"
}

#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <wlanapi.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <mutex>
#include <string>

namespace tmt {
namespace {

constexpr size_t kNameCacheMax = 512;
constexpr unsigned kHistoryWindowSec = 60;

const wchar_t kWindowClass[] = L"TMTPulseControllerWindow";
const UINT kMsgWhoami = WM_APP + 30;          // wake-up only: the results wait in g_whoami_done
const UINT kMsgNetworkChanged = WM_APP + 31;  // posted from the IP Helper notification thread
const UINT_PTR kTimerUsageFlush = 1;
const UINT_PTR kTimerNetworkSettled = 2;
const UINT kUsageFlushMs = 60 * 1000;
const UINT kNetworkSettleMs = 2000;           // one change arrives as a burst of notifications

struct WhoamiJob {
    HWND target;
    unsigned generation;
    std::string user_agent;
};

struct WhoamiResult {
    unsigned generation;
    bool ok;
    PulseWhoami who;
};

// Finished lookups on their way to the UI thread. The window message carries nothing: any
// program running as the user can post one, so it must never be read as a pointer.
std::mutex g_whoami_lock;
std::vector<WhoamiResult> g_whoami_done;

// One lookup on a thread of its own; the result is queued and the UI thread woken.
DWORD WINAPI WhoamiThread(LPVOID param)
{
    std::unique_ptr<WhoamiJob> job(static_cast<WhoamiJob *>(param));
    WhoamiResult result = {};
    result.generation = job->generation;
    result.ok = pulse_publicip_fetch(TMT_IS_BETA, job->user_agent.c_str(), &result.who) == MONITOR_OK;
    {
        std::lock_guard<std::mutex> guard(g_whoami_lock);
        g_whoami_done.push_back(result);
    }
    PostMessageW(job->target, kMsgWhoami, 0, 0);   // the window may be gone: Shutdown empties the queue
    return 0;
}

std::vector<WhoamiResult> TakeWhoamiResults()
{
    std::vector<WhoamiResult> done;
    std::lock_guard<std::mutex> guard(g_whoami_lock);
    done.swap(g_whoami_done);
    return done;
}

VOID NETIOAPI_API_ OnIpInterfaceChange(PVOID context, PMIB_IPINTERFACE_ROW, MIB_NOTIFICATION_TYPE)
{
    PostMessageW(static_cast<HWND>(context), kMsgNetworkChanged, 0, 0);
}

bool CopyIfChanged(char *dst, size_t size, const char *src)
{
    if (std::strcmp(dst, src) == 0)
        return false;
    std::snprintf(dst, size, "%s", src);
    return true;
}

void CopyLabel(char *dst, size_t size, unsigned int id)
{
    std::snprintf(dst, size, "%s", WideToUtf8(LoadStr(id)).c_str());
}

DWORD ReadDword(HKEY key, const wchar_t *name, DWORD fallback)
{
    DWORD value = 0, size = sizeof(value), type = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE *>(&value), &size) != ERROR_SUCCESS ||
        type != REG_DWORD)
        return fallback;
    return value;
}

void WriteDword(HKEY key, const wchar_t *name, DWORD value)
{
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE *>(&value), sizeof(value));
}

// File name part of a full path (either separator).
std::string FileNamePart(const std::wstring &path)
{
    size_t slash = path.find_last_of(L"\\/");
    return WideToUtf8(slash == std::wstring::npos ? path : path.substr(slash + 1));
}

// The stored process sort order; anything unknown is CPU.
PulseProcSort SortFromDword(DWORD value)
{
    return value == PULSE_PROC_SORT_MEMORY ? PULSE_PROC_SORT_MEMORY : PULSE_PROC_SORT_CPU;
}

// A string-table format with one %ls, filled without a length limit.
std::wstring Fill(unsigned int id, const std::wstring &value)
{
    std::wstring text = LoadStr(id);
    size_t at = text.find(L"%ls");
    if (at != std::wstring::npos)
        text.replace(at, 3, value);
    return text;
}

// Start of the local calendar day `days_back` days before the day of `now` (unix seconds).
int64_t LocalDayStart(int64_t now, int days_back)
{
    time_t t = static_cast<time_t>(now);
    struct tm local;
    if (localtime_s(&local, &t) != 0)
        return now - static_cast<int64_t>(days_back + 1) * 86400;
    local.tm_hour = 0;
    local.tm_min = 0;
    local.tm_sec = 0;
    local.tm_mday -= days_back;
    local.tm_isdst = -1;   // let the C runtime decide: days across a DST change are not 24 h
    time_t start = mktime(&local);
    return start == static_cast<time_t>(-1) ? now - static_cast<int64_t>(days_back + 1) * 86400
                                            : static_cast<int64_t>(start);
}

// The tray menu while it is open: the popup window of this thread whose menu holds `id`.
struct OpenMenu {
    UINT id;
    HWND window;
    HMENU menu;
};

BOOL CALLBACK FindOpenMenu(HWND hwnd, LPARAM lp)
{
    auto *found = reinterpret_cast<OpenMenu *>(lp);
    wchar_t cls[16];
    if (GetClassNameW(hwnd, cls, 16) == 0 || std::wcscmp(cls, L"#32768") != 0)
        return TRUE;
    HMENU menu = reinterpret_cast<HMENU>(SendMessageW(hwnd, MN_GETHMENU, 0, 0));
    if (!menu || GetMenuState(menu, found->id, MF_BYCOMMAND) == static_cast<UINT>(-1))
        return TRUE;
    found->window = hwnd;
    found->menu = menu;
    return FALSE;
}

bool OpenMenuWith(UINT id, OpenMenu *out)
{
    *out = { id, nullptr, nullptr };
    EnumThreadWindows(GetCurrentThreadId(), FindOpenMenu, reinterpret_cast<LPARAM>(out));
    return out->menu != nullptr;
}

// Replaces the text of a grayed row of the open tray menu, if it is open.
void UpdateOpenMenuRow(UINT id, const std::wstring &text)
{
    OpenMenu open;
    if (!OpenMenuWith(id, &open))
        return;
    ModifyMenuW(open.menu, id, MF_BYCOMMAND | MF_STRING | MF_GRAYED, id, text.c_str());
    RedrawWindow(open.window, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}

} // namespace

bool PulseController::Create(ModuleHost *host, HWND)
{
    host_ = host;
    LoadSettings();
    CopyLabel(cpu_label_, sizeof(cpu_label_), IDS_PULSE_TOOLTIP_CPU);
    CopyLabel(memory_label_, sizeof(memory_label_), IDS_PULSE_TOOLTIP_MEMORY);
    ResetHistory();

    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    window_ = CreateWindowExW(0, kWindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
    if (!window_)
        return false;
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    LoadUsage();
    SetTimer(window_, kTimerUsageFlush, kUsageFlushMs, nullptr);
    // Not fatal: without it the public IP is only refreshed when its cache expires.
    HANDLE change = nullptr;
    if (NotifyIpInterfaceChange(AF_UNSPEC, OnIpInterfaceChange, window_, FALSE, &change) == NO_ERROR)
        net_change_ = change;

    sampler_ = pulse_sampler_create(pulse_platform_backend(), OnSnapshot, this);
    if (!sampler_)
        return false;
    // Resume the opt-in lists the same way OnCommand starts them.
    if (show_processes_)
        StartProcesses();
    if (show_netapps_)
        StartNetApps();
    return pulse_sampler_start(sampler_, static_cast<unsigned int>(settings_.refresh_interval_sec)) != 0;
}

void PulseController::Shutdown()
{
    if (net_change_) {
        CancelMibChangeNotify2(static_cast<HANDLE>(net_change_));   // waits for a running callback
        net_change_ = nullptr;
    }
    pulse_sampler_destroy(sampler_);  // stops callbacks before `this` goes away
    sampler_ = nullptr;
    pulse_netapps_stop();
    netapps_running_ = false;
    // The tables outlive the sampler (pulse_sampler.h): free them only now.
    net_apps_destroy(netapps_);
    netapps_ = nullptr;
    proc_table_destroy(procs_);
    procs_ = nullptr;

    FlushUsage();
    if (window_) {
        KillTimer(window_, kTimerUsageFlush);
        KillTimer(window_, kTimerNetworkSettled);
        SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
        // A lookup still running posts to a window that is gone; its result is dropped unread.
        DestroyWindow(window_);
        window_ = nullptr;
    }
    TakeWhoamiResults();
    std::free(usage_);
    usage_ = nullptr;
}

LRESULT CALLBACK PulseController::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    auto *self = reinterpret_cast<PulseController *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case kMsgWhoami:
        // lParam is ignored on purpose (see g_whoami_done); a stray message finds nothing queued.
        if (self) {
            for (const WhoamiResult &result : TakeWhoamiResults())
                self->OnPublicIpResult(result.generation, result.ok, result.who);
        }
        return 0;
    case kMsgNetworkChanged:
        if (self)
            SetTimer(hwnd, kTimerNetworkSettled, kNetworkSettleMs, nullptr);   // restarts while changes keep coming
        return 0;
    case WM_TIMER:
        if (!self)
            return 0;
        if (wp == kTimerUsageFlush) {
            self->FlushUsage();
        } else if (wp == kTimerNetworkSettled) {
            KillTimer(hwnd, kTimerNetworkSettled);
            self->OnNetworkChanged();
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void PulseController::StartProcesses()
{
    if (!procs_)
        procs_ = proc_table_create(pulse_procs_source(), 512);
    top_procs_count_ = 0;
    top_memory_count_ = 0;
    if (sampler_ && procs_)
        pulse_sampler_set_procs(sampler_, procs_, kTopCount, OnProcs);
}

void PulseController::StopProcesses()
{
    // The table stays allocated: a tick in flight may still hold it (freed in Shutdown).
    if (sampler_)
        pulse_sampler_set_procs(sampler_, nullptr, 0, nullptr);
    top_procs_count_ = 0;
    top_memory_count_ = 0;
}

void PulseController::StartNetApps()
{
    if (!netapps_)
        netapps_ = net_apps_create(pulse_netapps_source());
    netapps_running_ = pulse_netapps_start() != 0;   // 0: no ETW rights, the list shows "Unavailable"
    top_apps_count_ = 0;
    if (sampler_ && netapps_ && netapps_running_)
        pulse_sampler_set_netapps(sampler_, netapps_, kTopCount, OnNetApps);
}

void PulseController::StopNetApps()
{
    if (sampler_)
        pulse_sampler_set_netapps(sampler_, nullptr, 0, nullptr);
    pulse_netapps_stop();
    netapps_running_ = false;
    top_apps_count_ = 0;
}

void PulseController::ResetHistory()
{
    unsigned capacity =
        pulse_history_capacity_for(static_cast<unsigned>(settings_.refresh_interval_sec), kHistoryWindowSec);
    pulse_history_init(&rx_history_, capacity);
    pulse_history_init(&tx_history_, capacity);
}

std::string PulseController::ProcessName(int32_t pid)
{
    auto it = names_.find(pid);
    if (it != names_.end())
        return it->second;
    if (names_.size() >= kNameCacheMax)
        names_.clear();

    std::string name;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (h) {
        wchar_t path[MAX_PATH];
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameW(h, 0, path, &size) && size > 0)
            name = FileNamePart(std::wstring(path, size));
        CloseHandle(h);
    }
    if (name.empty()) {
        char num[16];
        std::snprintf(num, sizeof(num), "%d", static_cast<int>(pid));
        name = WideToUtf8(LoadStrWithArg(IDS_PULSE_MENU_PID, num));
    }
    names_[pid] = name;
    return name;
}

std::wstring PulseController::WifiName()
{
    // wlanapi.dll is loaded on demand: Windows editions without the WLAN feature do not have it,
    // and Pulse must start there too. Called only while the menu is being built.
    HMODULE wlan = LoadLibraryExW(L"wlanapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!wlan)
        return std::wstring();
    auto open = reinterpret_cast<decltype(&WlanOpenHandle)>(GetProcAddress(wlan, "WlanOpenHandle"));
    auto close = reinterpret_cast<decltype(&WlanCloseHandle)>(GetProcAddress(wlan, "WlanCloseHandle"));
    auto enumerate = reinterpret_cast<decltype(&WlanEnumInterfaces)>(GetProcAddress(wlan, "WlanEnumInterfaces"));
    auto query = reinterpret_cast<decltype(&WlanQueryInterface)>(GetProcAddress(wlan, "WlanQueryInterface"));
    auto release = reinterpret_cast<decltype(&WlanFreeMemory)>(GetProcAddress(wlan, "WlanFreeMemory"));

    std::wstring name;
    DWORD version = 0;
    HANDLE client = nullptr;
    // Opening fails while the WLAN AutoConfig service is off.
    if (open && close && enumerate && query && release && open(2, nullptr, &version, &client) == ERROR_SUCCESS) {
        WLAN_INTERFACE_INFO_LIST *list = nullptr;
        if (enumerate(client, nullptr, &list) == ERROR_SUCCESS && list) {
            for (DWORD i = 0; i < list->dwNumberOfItems && name.empty(); i++) {
                const WLAN_INTERFACE_INFO &iface = list->InterfaceInfo[i];
                if (iface.isState != wlan_interface_state_connected)
                    continue;
                DWORD size = 0;
                void *data = nullptr;
                // ERROR_ACCESS_DENIED while location access is off (Windows 11 24H2 and later).
                if (query(client, &iface.InterfaceGuid, wlan_intf_opcode_current_connection, nullptr, &size, &data,
                          nullptr) != ERROR_SUCCESS || !data)
                    continue;
                if (size >= sizeof(WLAN_CONNECTION_ATTRIBUTES)) {
                    const DOT11_SSID &ssid =
                        static_cast<const WLAN_CONNECTION_ATTRIBUTES *>(data)->wlanAssociationAttributes.dot11Ssid;
                    int len = ssid.uSSIDLength <= DOT11_SSID_MAX_LENGTH ? static_cast<int>(ssid.uSSIDLength) : 0;
                    const char *bytes = reinterpret_cast<const char *>(ssid.ucSSID);
                    wchar_t buf[DOT11_SSID_MAX_LENGTH];
                    // An SSID is raw bytes, usually UTF-8; anything else is read in the ANSI code page.
                    int n = len ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, len, buf, DOT11_SSID_MAX_LENGTH)
                                : 0;
                    if (n <= 0 && len)
                        n = MultiByteToWideChar(CP_ACP, 0, bytes, len, buf, DOT11_SSID_MAX_LENGTH);
                    if (n > 0)
                        name.assign(buf, static_cast<size_t>(n));
                }
                release(data);
            }
            release(list);
        }
        close(client, nullptr);
    }
    FreeLibrary(wlan);

    // Control characters (a hidden network reports NULs) never reach the menu; a blank name shows no row.
    for (wchar_t &ch : name) {
        if (ch < 0x20)
            ch = L' ';
    }
    if (name.find_first_not_of(L' ') == std::wstring::npos)
        name.clear();
    return name;
}

void PulseController::LoadSettings()
{
    pulse_settings_defaults(&settings_);
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RegistrySubkey(product_id_, TMT_IS_BETA != 0).c_str(), 0, KEY_READ, &key) !=
        ERROR_SUCCESS)
        return;
    settings_.show_memory = ReadDword(key, L"ShowMemory", 1) != 0;
    settings_.show_cpu = ReadDword(key, L"ShowCPU", 1) != 0;
    settings_.show_network = ReadDword(key, L"ShowNetwork", 1) != 0;
    int interval = static_cast<int>(ReadDword(key, L"RefreshInterval", 1));
    settings_.refresh_interval_sec = pulse_settings_valid_interval(interval) ? interval : 1;
    show_processes_ = ReadDword(key, L"ShowProcesses", 0) != 0;
    show_netapps_ = ReadDword(key, L"ShowNetApps", 0) != 0;
    settings_.show_temperature = ReadDword(key, L"ShowTemperature", 1) != 0;
    proc_sort_ = SortFromDword(ReadDword(key, L"ProcessSort", PULSE_PROC_SORT_CPU));
    show_public_ip_ = ReadDword(key, L"ShowPublicIP", 1) != 0;
    RegCloseKey(key);
}

void PulseController::SaveSettings() const
{
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RegistrySubkey(product_id_, TMT_IS_BETA != 0).c_str(), 0, nullptr, 0,
                        KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return;
    WriteDword(key, L"ShowMemory", settings_.show_memory ? 1 : 0);
    WriteDword(key, L"ShowCPU", settings_.show_cpu ? 1 : 0);
    WriteDword(key, L"ShowNetwork", settings_.show_network ? 1 : 0);
    WriteDword(key, L"ShowProcesses", show_processes_ ? 1 : 0);
    WriteDword(key, L"ShowNetApps", show_netapps_ ? 1 : 0);
    WriteDword(key, L"ShowTemperature", settings_.show_temperature ? 1 : 0);
    WriteDword(key, L"ProcessSort", static_cast<DWORD>(proc_sort_));
    WriteDword(key, L"ShowPublicIP", show_public_ip_ ? 1 : 0);
    WriteDword(key, L"RefreshInterval", static_cast<DWORD>(settings_.refresh_interval_sec));
    RegCloseKey(key);
}

// %LOCALAPPDATA%\<bundle id>\Pulse\usage.bin, one folder per channel (the bundle id ends in ".beta"
// on the beta channel), the same layout as the macOS Application Support folder.
void PulseController::LoadUsage()
{
    usage_ = static_cast<UsageLedger *>(std::calloc(1, sizeof(UsageLedger)));
    if (!usage_)
        return;
    usage_ledger_init(usage_);

    wchar_t base[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, static_cast<DWORD>(sizeof(base) / sizeof(base[0])));
    char bundle[64];
    if (n == 0 || n >= sizeof(base) / sizeof(base[0]) ||
        hub_bundle_id(hub_app_find(WideToUtf8(product_id_).c_str()), TMT_IS_BETA, bundle, sizeof(bundle)) != 0)
        return;   // no folder: usage is counted for this run only
    std::wstring dir = std::wstring(base, n) + L"\\" + Utf8ToWide(bundle);
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\Pulse";
    CreateDirectoryW(dir.c_str(), nullptr);
    // The core opens the file with the C runtime, which takes UTF-8 paths (app.manifest sets
    // the UTF-8 active code page).
    usage_path_ = WideToUtf8(dir + L"\\usage.bin");
    usage_ledger_load(usage_, usage_path_.c_str());   // failure leaves it empty
}

void PulseController::FlushUsage()
{
    if (usage_ && usage_->dirty && !usage_path_.empty())
        usage_ledger_save(usage_, usage_path_.c_str());
}

std::vector<MenuEntry> PulseController::UsageRows() const
{
    std::vector<MenuEntry> rows;
    if (usage_) {
        const int64_t now = static_cast<int64_t>(time(nullptr));
        const int64_t hour_end = (now / 3600 + 1) * 3600;   // end of the running hourly bucket
        const struct {
            unsigned int label;
            int64_t from;
        } ranges[] = {
            { IDS_PULSE_USAGE_TODAY, LocalDayStart(now, 0) },
            { IDS_PULSE_USAGE_24H, hour_end - 24 * 3600 },
            { IDS_PULSE_USAGE_7D, LocalDayStart(now, 6) },
            { IDS_PULSE_USAGE_30D, LocalDayStart(now, 29) },
        };
        for (const auto &range : ranges) {
            uint64_t rx = 0, tx = 0;
            usage_ledger_sum(usage_, range.from, hour_end, &rx, &tx);
            char down[32], up[32];
            format_bytes(rx, down, sizeof(down));
            format_bytes(tx, up, sizeof(up));
            rows.push_back(MenuEntry::MakeItem(
                0, LoadStrWithArgs3(IDS_PULSE_USAGE_ROW, WideToUtf8(LoadStr(range.label)).c_str(), down, up), false,
                true));
        }
    } else {
        rows.push_back(MenuEntry::MakeItem(0, LoadStr(IDS_PULSE_MENU_UNAVAILABLE), false, true));
    }
    rows.push_back(MenuEntry::MakeSeparator());
    rows.push_back(MenuEntry::MakeItem(0, LoadStrWithAppName(IDS_PULSE_USAGE_NOTE), false, true));
    return rows;
}

void PulseController::InvalidatePublicIp()
{
    have_whoami_ = false;
    whoami_ = {};
    whoami_generation_++;   // a lookup in flight is dropped when it reports back
    fetch_again_ = false;
}

// Same policy as the macOS panel: looked up when the details are opened, reused for
// PULSE_WHOAMI_CACHE_SEC, looked up again when the network changes while they are open.
void PulseController::RefreshPublicIp(bool force)
{
    if (!show_public_ip_) {
        InvalidatePublicIp();
        return;
    }
    if (force)
        InvalidatePublicIp();
    if (have_whoami_ && pulse_whoami_cache_fresh(whoami_at_ms_, GetTickCount64()))
        return;
    if (fetch_running_) {
        fetch_again_ = true;   // one request at a time; start over when it returns
        return;
    }
    if (!window_)
        return;
    auto job = std::make_unique<WhoamiJob>();
    job->target = window_;
    job->generation = whoami_generation_;
    // App name and version only: nothing about the user or the machine.
    job->user_agent = WideToUtf8(TMT_APP_NAME_W) + "/" + TMT_APP_VERSION;
    HANDLE thread = CreateThread(nullptr, 0, WhoamiThread, job.get(), 0, nullptr);
    if (!thread)
        return;
    job.release();
    CloseHandle(thread);
    fetch_running_ = true;
}

void PulseController::OnPublicIpResult(unsigned generation, bool ok, const PulseWhoami &who)
{
    fetch_running_ = false;
    bool again = fetch_again_;
    fetch_again_ = false;
    if (!show_public_ip_)
        return;
    if (generation != whoami_generation_) {
        // Invalidated while it ran (network change, setting toggled): only a waiting request counts.
        if (again)
            RefreshPublicIp(false);
        return;
    }
    if (ok) {
        whoami_ = who;
        have_whoami_ = true;
        whoami_at_ms_ = GetTickCount64();
    }
    UpdateOpenMenuRow(IDM_PULSE_PUBLIC_IP_ROW, PublicIpRow());
    UpdateOpenMenuRow(IDM_PULSE_LOCATION_ROW, LocationRow());
}

void PulseController::OnNetworkChanged()
{
    if (!show_public_ip_)
        return;
    InvalidatePublicIp();
    OpenMenu open;
    if (OpenMenuWith(IDM_PULSE_PUBLIC_IP_ROW, &open)) {
        UpdateOpenMenuRow(IDM_PULSE_PUBLIC_IP_ROW, PublicIpRow());
        UpdateOpenMenuRow(IDM_PULSE_LOCATION_ROW, LocationRow());
        RefreshPublicIp(false);
    }
}

std::wstring PulseController::PublicIpRow() const
{
    return Fill(IDS_PULSE_MENU_PUBLIC_IP, have_whoami_ ? Utf8ToWide(whoami_.ip) : std::wstring(L"--"));
}

std::wstring PulseController::LocationRow() const
{
    char location[200] = "";
    if (have_whoami_)
        pulse_whoami_location(&whoami_, location, sizeof(location));
    return Fill(IDS_PULSE_MENU_LOCATION, location[0] ? Utf8ToWide(location) : std::wstring(L"--"));
}

void PulseController::OnSnapshot(const MonitorSnapshot *snapshot, void *user_data)
{
    static_cast<PulseController *>(user_data)->ApplySnapshot(*snapshot);
}

void PulseController::OnProcs(const PulseProcEntry *by_cpu, size_t cpu_count, const PulseProcEntry *by_memory,
                              size_t memory_count, MonitorResult result, void *user_data)
{
    auto *self = static_cast<PulseController *>(user_data);
    if (!self->show_processes_ || result != MONITOR_OK) {
        self->top_procs_count_ = 0;
        self->top_memory_count_ = 0;
        return;
    }
    // The lists only feed MenuEntries (built when the menu opens): no tooltip refresh for them.
    self->top_procs_count_ = cpu_count < kTopCount ? cpu_count : kTopCount;
    std::memcpy(self->top_procs_, by_cpu, self->top_procs_count_ * sizeof(PulseProcEntry));
    self->top_memory_count_ = memory_count < kTopCount ? memory_count : kTopCount;
    std::memcpy(self->top_memory_, by_memory, self->top_memory_count_ * sizeof(PulseProcEntry));
}

void PulseController::OnNetApps(const PulseNetAppEntry *entries, size_t count, MonitorResult result, void *user_data)
{
    auto *self = static_cast<PulseController *>(user_data);
    if (!self->show_netapps_ || result != MONITOR_OK) {
        self->top_apps_count_ = 0;
        return;
    }
    self->top_apps_count_ = count < kTopCount ? count : kTopCount;
    std::memcpy(self->top_apps_, entries, self->top_apps_count_ * sizeof(PulseNetAppEntry));
}

void PulseController::ApplySnapshot(const MonitorSnapshot &s)
{
    char buf[32];
    bool changed = false;
    const bool network_ok = s.status.network == MONITOR_OK;

    last_ = s;
    if (usage_) {
        if (network_ok)
            usage_ledger_feed(usage_, static_cast<int64_t>(time(nullptr)), s.network.rx_bytes_total,
                              s.network.tx_bytes_total);
        else
            usage_ledger_reset_baseline(usage_);
    }
    pulse_history_push(&rx_history_, network_ok ? s.network.rx_bytes_per_sec : NAN);
    pulse_history_push(&tx_history_, network_ok ? s.network.tx_bytes_per_sec : NAN);

    if (s.status.cpu == MONITOR_OK)
        format_percent(s.cpu.total_usage, buf, sizeof(buf));
    else
        std::snprintf(buf, sizeof(buf), "--%%");
    changed |= CopyIfChanged(texts_.cpu, sizeof(texts_.cpu), buf);

    if (s.status.memory == MONITOR_OK)
        format_percent(s.memory.usage_percent, buf, sizeof(buf));
    else
        std::snprintf(buf, sizeof(buf), "--%%");
    changed |= CopyIfChanged(texts_.memory, sizeof(texts_.memory), buf);

    bool temperature_ok = s.status.temperature == MONITOR_OK && s.temperature.available;
    format_temperature(s.temperature.temperature_celsius, temperature_ok, buf, sizeof(buf));
    changed |= CopyIfChanged(texts_.temperature, sizeof(texts_.temperature), buf);
    if (temperature_ok != has_temperature_) {
        has_temperature_ = temperature_ok;
        changed = true;
    }

    if (network_ok) {
        format_transfer_rate(s.network.tx_bytes_per_sec, buf, sizeof(buf));
        changed |= CopyIfChanged(texts_.upload, sizeof(texts_.upload), buf);
        format_transfer_rate(s.network.rx_bytes_per_sec, buf, sizeof(buf));
        changed |= CopyIfChanged(texts_.download, sizeof(texts_.download), buf);
    } else {
        changed |= CopyIfChanged(texts_.upload, sizeof(texts_.upload), "--");
        changed |= CopyIfChanged(texts_.download, sizeof(texts_.download), "--");
    }

    has_texts_ = true;
    if (changed && host_)
        host_->TooltipChanged();
}

bool PulseController::Tooltip(wchar_t *out, size_t capacity)
{
    if (!has_texts_)
        return false;
    PulseTrayText t = { cpu_label_, texts_.cpu, memory_label_, texts_.memory,
                        texts_.upload, texts_.download,
                        settings_.show_cpu, settings_.show_memory, settings_.show_network,
                        texts_.temperature, settings_.show_temperature && has_temperature_ };
    char utf8[PULSE_TRAY_TOOLTIP_MAX];
    pulse_tray_tooltip(&t, utf8, sizeof(utf8));

    // The tooltip is at most PULSE_TRAY_TOOLTIP_MAX bytes, so it fits a 128-unit szTip;
    // MultiByteToWideChar fails rather than truncating if a caller passes less room.
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out, static_cast<int>(capacity));
    if (n <= 1)
        out[0] = L'\0';   // nothing shown or conversion failed: the host shows the app name
    return true;
}

std::vector<MenuEntry> PulseController::MenuEntries()
{
    const char *placeholder = "--";
    auto row = [&](unsigned int id, const char *value) {
        return MenuEntry::MakeItem(0, LoadStrWithArg(id, value), false, true);
    };

    std::vector<MenuEntry> menu;
    menu.push_back(MenuEntry::MakeItem(0, LoadStr(IDS_PULSE_MENU_HEADER), false, true));
    if (has_texts_ && last_.status.cpu == MONITOR_OK) {
        char user[16], system[16];
        format_percent(last_.cpu.user_usage, user, sizeof(user));
        format_percent(last_.cpu.system_usage, system, sizeof(system));
        menu.push_back(MenuEntry::MakeItem(0, LoadStrWithArgs3(IDS_PULSE_MENU_CPU_DETAIL, texts_.cpu, user, system),
                                           false, true));
    } else {
        menu.push_back(row(IDS_PULSE_MENU_CPU, has_texts_ ? texts_.cpu : placeholder));
    }
    if (has_texts_ && last_.status.memory == MONITOR_OK) {
        char used[32], total[32];
        format_bytes(last_.memory.used_bytes, used, sizeof(used));
        format_bytes(last_.memory.total_bytes, total, sizeof(total));
        menu.push_back(MenuEntry::MakeItem(
            0, LoadStrWithArgs3(IDS_PULSE_MENU_MEMORY_DETAIL, texts_.memory, used, total), false, true));
    } else {
        menu.push_back(row(IDS_PULSE_MENU_MEMORY, has_texts_ ? texts_.memory : placeholder));
    }
    menu.push_back(row(IDS_PULSE_MENU_TEMPERATURE, has_texts_ ? texts_.temperature : "--\xC2\xB0"));
    menu.push_back(MenuEntry::MakeSeparator());
    menu.push_back(row(IDS_PULSE_MENU_UPLOAD, has_texts_ ? texts_.upload : placeholder));
    menu.push_back(row(IDS_PULSE_MENU_DOWNLOAD, has_texts_ ? texts_.download : placeholder));
    {
        char down[32] = "--", up[32] = "--";
        if (pulse_history_count(&rx_history_) > 0) {
            format_transfer_rate(pulse_history_max(&rx_history_), down, sizeof(down));
            format_transfer_rate(pulse_history_max(&tx_history_), up, sizeof(up));
        }
        menu.push_back(MenuEntry::MakeItem(0, LoadStrWithArgs3(IDS_PULSE_MENU_PEAK, down, up, ""), false, true));
    }
    menu.push_back(MenuEntry::MakeSeparator());

    // Network info is read when the menu opens, not on every tick.
    PulseNetInfo info;
    bool have_info = pulse_netinfo_get(&info) == MONITOR_OK;
    unsigned int kind_id = info.kind == PULSE_IF_WIFI ? IDS_PULSE_IF_WIFI
                         : info.kind == PULSE_IF_ETHERNET ? IDS_PULSE_IF_ETHERNET : IDS_PULSE_IF_OTHER;
    menu.push_back(row(IDS_PULSE_MENU_IFACE, have_info ? WideToUtf8(LoadStr(kind_id)).c_str() : placeholder));
    menu.push_back(row(IDS_PULSE_MENU_IPV4, have_info && info.ipv4[0] ? info.ipv4 : placeholder));
    menu.push_back(row(IDS_PULSE_MENU_IPV6, have_info && info.ipv6[0] ? info.ipv6 : placeholder));
    if (have_info && info.kind == PULSE_IF_WIFI) {
        // The WLAN query is synchronous; reuse it for 10 s so reopening the menu stays instant.
        ULONGLONG now = GetTickCount64();
        if (!wifi_name_at_ || now - wifi_name_at_ > 10000) {
            wifi_name_ = WifiName();   // empty: no Wi-Fi, service off or no location access
            wifi_name_at_ = now;
        }
        const std::wstring &ssid = wifi_name_;
        if (!ssid.empty())
            menu.push_back(MenuEntry::MakeItem(0, LoadStrWithArg(IDS_PULSE_MENU_WIFI_NAME, WideToUtf8(ssid).c_str()),
                                               false, true));
    }
    if (show_public_ip_) {
        // The rows carry an id so a lookup that returns while the menu is open can fill them in.
        RefreshPublicIp(false);
        menu.push_back(MenuEntry::MakeItem(IDM_PULSE_PUBLIC_IP_ROW, PublicIpRow(), false, true));
        menu.push_back(MenuEntry::MakeItem(IDM_PULSE_LOCATION_ROW, LocationRow(), false, true));
    }
    menu.push_back(MenuEntry::MakeSeparator());

    menu.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_PULSE_MENU_USAGE), UsageRows()));

    auto unavailable = [&]() {
        return std::vector<MenuEntry>{ MenuEntry::MakeItem(0, LoadStr(IDS_PULSE_MENU_UNAVAILABLE), false, true) };
    };
    // Every tick delivers both rankings, so a new sort order shows at once.
    const bool by_memory = proc_sort_ == PULSE_PROC_SORT_MEMORY;
    const PulseProcEntry *top = by_memory ? top_memory_ : top_procs_;
    const size_t top_count = show_processes_ ? (by_memory ? top_memory_count_ : top_procs_count_) : 0;
    std::vector<MenuEntry> proc_rows;
    for (size_t i = 0; i < top_count; i++) {
        char cpu[16], mem[16];
        format_percent(top[i].cpu_percent, cpu, sizeof(cpu));
        format_bytes(top[i].resident_bytes, mem, sizeof(mem));
        proc_rows.push_back(MenuEntry::MakeItem(
            0, LoadStrWithArgs3(IDS_PULSE_MENU_PROC_ROW, ProcessName(top[i].pid).c_str(), cpu, mem), false, true));
    }
    if (proc_rows.empty())
        proc_rows = unavailable();
    proc_rows.push_back(MenuEntry::MakeSeparator());
    proc_rows.push_back(MenuEntry::MakeItem(IDM_PULSE_SORT_CPU, LoadStr(IDS_PULSE_MENU_SORT_CPU),
                                            proc_sort_ == PULSE_PROC_SORT_CPU, !show_processes_));
    proc_rows.push_back(MenuEntry::MakeItem(IDM_PULSE_SORT_MEMORY, LoadStr(IDS_PULSE_MENU_SORT_MEMORY),
                                            proc_sort_ == PULSE_PROC_SORT_MEMORY, !show_processes_));
    menu.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_PULSE_MENU_TOP_PROCESSES), proc_rows));

    std::vector<MenuEntry> app_rows;
    if (show_netapps_ && netapps_running_ && top_apps_count_ > 0) {
        for (size_t i = 0; i < top_apps_count_; i++) {
            char up[32], down[32];
            format_transfer_rate(top_apps_[i].tx_bytes_per_sec, up, sizeof(up));
            format_transfer_rate(top_apps_[i].rx_bytes_per_sec, down, sizeof(down));
            app_rows.push_back(MenuEntry::MakeItem(
                0, LoadStrWithArgs3(IDS_PULSE_MENU_NETAPP_ROW, ProcessName(top_apps_[i].pid).c_str(), up, down),
                false, true));
        }
    } else {
        app_rows = unavailable();
    }
    menu.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_PULSE_MENU_TOP_NETAPPS), app_rows));
    menu.push_back(MenuEntry::MakeSeparator());

    menu.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_PULSE_MENU_REFRESH_RATE), {
        MenuEntry::MakeItem(IDM_PULSE_INTERVAL_1, LoadStr(IDS_PULSE_MENU_INTERVAL_1), settings_.refresh_interval_sec == 1),
        MenuEntry::MakeItem(IDM_PULSE_INTERVAL_2, LoadStr(IDS_PULSE_MENU_INTERVAL_2), settings_.refresh_interval_sec == 2),
        MenuEntry::MakeItem(IDM_PULSE_INTERVAL_5, LoadStr(IDS_PULSE_MENU_INTERVAL_5), settings_.refresh_interval_sec == 5),
    }));
    menu.push_back(MenuEntry::MakeSubmenu(LoadStr(IDS_PULSE_MENU_SHOW), {
        MenuEntry::MakeItem(IDM_PULSE_SHOW_MEMORY, LoadStr(IDS_PULSE_MENU_SHOW_MEMORY), settings_.show_memory),
        MenuEntry::MakeItem(IDM_PULSE_SHOW_CPU, LoadStr(IDS_PULSE_MENU_SHOW_CPU), settings_.show_cpu),
        MenuEntry::MakeItem(IDM_PULSE_SHOW_TEMPERATURE, LoadStr(IDS_PULSE_MENU_SHOW_TEMPERATURE),
                            settings_.show_temperature != 0),
        MenuEntry::MakeItem(IDM_PULSE_SHOW_NETWORK, LoadStr(IDS_PULSE_MENU_SHOW_NETWORK), settings_.show_network),
        MenuEntry::MakeItem(IDM_PULSE_SHOW_PROCESSES, LoadStr(IDS_PULSE_MENU_SHOW_PROCESSES), show_processes_),
        MenuEntry::MakeItem(IDM_PULSE_SHOW_NETAPPS, LoadStr(IDS_PULSE_MENU_SHOW_NETAPPS), show_netapps_),
    }));
    menu.push_back(MenuEntry::MakeItem(IDM_PULSE_SHOW_PUBLIC_IP, LoadStr(IDS_PULSE_MENU_SHOW_PUBLIC_IP),
                                       show_public_ip_));
    return menu;
}

void PulseController::OnCommand(UINT id)
{
    switch (id) {
    case IDM_PULSE_INTERVAL_1:
    case IDM_PULSE_INTERVAL_2:
    case IDM_PULSE_INTERVAL_5:
        settings_.refresh_interval_sec = static_cast<int>(id - IDM_PULSE_INTERVAL_1 + 1);
        if (sampler_)
            pulse_sampler_set_interval(sampler_, static_cast<unsigned int>(settings_.refresh_interval_sec));
        ResetHistory();   // the 60 s window holds a different number of samples
        SaveSettings();
        return;
    case IDM_PULSE_SHOW_MEMORY: settings_.show_memory = !settings_.show_memory; SaveSettings(); host_->TooltipChanged(); return;
    case IDM_PULSE_SHOW_CPU: settings_.show_cpu = !settings_.show_cpu; SaveSettings(); host_->TooltipChanged(); return;
    case IDM_PULSE_SHOW_NETWORK: settings_.show_network = !settings_.show_network; SaveSettings(); host_->TooltipChanged(); return;
    case IDM_PULSE_SHOW_TEMPERATURE:
        settings_.show_temperature = !settings_.show_temperature;
        SaveSettings();
        host_->TooltipChanged();
        return;
    case IDM_PULSE_SORT_CPU:
    case IDM_PULSE_SORT_MEMORY:
        proc_sort_ = id == IDM_PULSE_SORT_MEMORY ? PULSE_PROC_SORT_MEMORY : PULSE_PROC_SORT_CPU;
        SaveSettings();
        return;
    case IDM_PULSE_SHOW_PROCESSES:
        show_processes_ = !show_processes_;
        if (show_processes_)
            StartProcesses();
        else
            StopProcesses();
        SaveSettings();
        return;
    case IDM_PULSE_SHOW_NETAPPS:
        show_netapps_ = !show_netapps_;
        if (show_netapps_)
            StartNetApps();
        else
            StopNetApps();
        SaveSettings();
        return;
    case IDM_PULSE_SHOW_PUBLIC_IP:
        show_public_ip_ = !show_public_ip_;
        InvalidatePublicIp();   // off: forget the address; on: the next menu looks it up
        SaveSettings();
        return;
    }
}

void PulseController::OnResume()
{
    // The worker drops the rate baselines of the snapshot and of both lists.
    if (sampler_)
        pulse_sampler_reset_deltas(sampler_);
    if (usage_)
        usage_ledger_reset_baseline(usage_);
}

} // namespace tmt
