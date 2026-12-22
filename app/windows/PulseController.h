// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ModuleController.h"
#include "monitor.h"
#include "net_apps.h"
#include "proc_table.h"
#include "pulse_history.h"
#include "pulse_netinfo.h"
#include "pulse_sampler.h"
#include "usage_ledger.h"
#include "whoami.h"

namespace tmt {

// Pulse: samples CPU, memory, temperature and network, shows them in the tray tooltip, and
// lists details (data usage, public IP, top processes, top network apps) in the tray menu.
class PulseController : public ModuleController {
public:
    explicit PulseController(std::wstring product_id) : product_id_(std::move(product_id)) {}
    ~PulseController() override { Shutdown(); }

    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;
    void OnResume() override;

private:
    static void OnSnapshot(const MonitorSnapshot *snapshot, void *user_data);
    static void OnProcs(const PulseProcEntry *by_cpu, size_t cpu_count, const PulseProcEntry *by_memory,
                        size_t memory_count, MonitorResult result, void *user_data);
    static void OnNetApps(const PulseNetAppEntry *entries, size_t count, MonitorResult result, void *user_data);
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void ApplySnapshot(const MonitorSnapshot &s);
    void LoadSettings();
    void SaveSettings() const;
    void StartProcesses();
    void StopProcesses();
    void StartNetApps();
    void StopNetApps();
    void ResetHistory();
    std::string ProcessName(int32_t pid);
    static std::wstring WifiName();

    // Data usage ledger (UI thread only).
    void LoadUsage();
    void FlushUsage();
    std::vector<MenuEntry> UsageRows() const;

    // Public IP: never fetched while the setting is off.
    void RefreshPublicIp(bool force);
    void InvalidatePublicIp();
    void OnPublicIpResult(unsigned generation, bool ok, const PulseWhoami &who);
    void OnNetworkChanged();
    std::wstring PublicIpRow() const;
    std::wstring LocationRow() const;

    struct Texts {
        char cpu[16];
        char memory[16];
        char temperature[16];
        char upload[32];
        char download[32];
    };

    std::wstring product_id_;
    ModuleHost *host_ = nullptr;
    HWND window_ = nullptr;          // message-only: timers and results posted by worker threads
    PulseSampler *sampler_ = nullptr;
    PulseSettings settings_ = {};
    Texts texts_ = {};
    bool has_texts_ = false;
    bool has_temperature_ = false;   // the last snapshot had a reading
    MonitorSnapshot last_ = {};      // details for the menu rows
    char cpu_label_[16] = {};
    char memory_label_[16] = {};

    // Download / upload rates of the last 60 seconds (peak row).
    PulseHistory rx_history_ = {};
    PulseHistory tx_history_ = {};

    // Opt-in lists (default off), sampled on the sampler's worker and delivered here.
    static constexpr size_t kTopCount = 5;
    bool show_processes_ = false;
    bool show_netapps_ = false;
    PulseProcSort proc_sort_ = PULSE_PROC_SORT_CPU;
    bool netapps_running_ = false;
    PulseProcTable *procs_ = nullptr;      // freed only after the sampler is destroyed
    PulseNetAppTable *netapps_ = nullptr;  // same
    PulseProcEntry top_procs_[kTopCount] = {};
    size_t top_procs_count_ = 0;
    PulseProcEntry top_memory_[kTopCount] = {};
    size_t top_memory_count_ = 0;
    PulseNetAppEntry top_apps_[kTopCount] = {};
    size_t top_apps_count_ = 0;
    std::unordered_map<int32_t, std::string> names_;   // pid -> file name, touched when building rows
    std::wstring wifi_name_;             // last WifiName(), reused for a few seconds (menu builds)
    unsigned long long wifi_name_at_ = 0;

    UsageLedger *usage_ = nullptr;   // allocated once in Create
    std::string usage_path_;         // UTF-8

    bool show_public_ip_ = true;
    bool have_whoami_ = false;
    PulseWhoami whoami_ = {};
    unsigned long long whoami_at_ms_ = 0;   // monotonic
    unsigned whoami_generation_ = 0;        // bumped by InvalidatePublicIp: older results are dropped
    bool fetch_running_ = false;
    bool fetch_again_ = false;
    void *net_change_ = nullptr;            // NotifyIpInterfaceChange handle
};

} // namespace tmt
