// Shared test doubles: a controller that behaves like an OpenRGB 1.0 device seen
// through the background service (optional), and a minimal plugin API.
#pragma once
#include <QApplication>
#include <QElapsedTimer>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include "OpenRGBPluginInterface.h"
#include "ResourceManagerCallback.h"
using clk = std::chrono::steady_clock;

// echo: 0 = local device (no service), 1 = service echoes every applied frame (merged
// per device like the real send queue), 2 = same but the send thread only wakes every
// 45 ms (heavy merging), 3 = service, but most echoes never arrive
class FakeController : public RGBControllerInterface
{
public:
    std::string name, loc;
    struct Z { std::string name; zone_type type; unsigned int count, start; };
    std::vector<Z> zones;
    std::vector<RGBColor> colors;
    std::vector<RGBControllerCallback> cbs; std::vector<void*> args; std::mutex cbm;
    std::atomic<int> updates{0}, custom_mode_calls{0}, applied{0};
    std::atomic<double> lag_ms{0};
    int hw_ms = 0, echo = 0, processed = 0;
    std::deque<std::pair<clk::time_point, std::vector<RGBColor>>> queue; std::mutex qm;
    std::vector<RGBColor> applied_colors; std::mutex am;
    std::atomic<bool> run{true}, echo_pending{false};
    std::thread server, sender;

    FakeController(std::string n, std::string l, int hw = 0, int e = 0) : name(n), loc(l), hw_ms(hw), echo(e)
    {
        if(echo == 0) return;
        server = std::thread([this]() {
            while(run) {
                clk::time_point t; std::vector<RGBColor> cols; bool has = false;
                { std::lock_guard<std::mutex> g(qm); if(!queue.empty()) { t = queue.front().first; cols = queue.front().second; queue.pop_front(); has = true; } }
                if(!has) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); continue; }
                std::this_thread::sleep_for(std::chrono::milliseconds(hw_ms));
                applied++; processed++;
                { std::lock_guard<std::mutex> g(am); applied_colors = cols; }
                lag_ms = std::chrono::duration<double, std::milli>(clk::now() - t).count();
                if(echo == 1 || echo == 2 || (echo == 3 && processed % 8 == 0)) echo_pending = true;
            }
        });
        sender = std::thread([this]() {
            while(run) {
                std::this_thread::sleep_for(std::chrono::milliseconds(echo == 2 ? 45 : 2));
                if(echo_pending.exchange(false)) {
                    { std::lock_guard<std::mutex> g(am); if(applied_colors.size() == colors.size()) colors = applied_colors; }  // echo carries the applied colours
                    Signal(RGBCONTROLLER_UPDATE_REASON_UPDATELEDS);
                }
            }
        });
    }
    ~FakeController() { run = false; if(server.joinable()) server.join(); if(sender.joinable()) sender.join(); }
    void AddZone(std::string zn, zone_type t, unsigned int count)
    {
        zones.push_back(Z{zn, t, count, (unsigned int)colors.size()});
        colors.resize(colors.size() + count, 0);
    }
    void Signal(unsigned int r)
    {
        std::vector<RGBControllerCallback> c; std::vector<void*> a;
        { std::lock_guard<std::mutex> g(cbm); c = cbs; a = args; }
        for(size_t i = 0; i < c.size(); i++) c[i](a[i], r, this);
    }
    int QueueLen() { std::lock_guard<std::mutex> g(qm); return (int)queue.size(); }
    size_t Callbacks() { std::lock_guard<std::mutex> g(cbm); return cbs.size(); }

    std::string GetName() override { return name; }
    std::string GetLocation() override { return loc; }
    std::string GetSerial() override { return ""; }
    unsigned int GetZoneCount() override { return zones.size(); }
    std::string GetZoneName(unsigned int z) override { return zones[z].name; }
    unsigned int GetZoneStartIndex(unsigned int z) override { return zones[z].start; }
    unsigned int GetZoneLEDsCount(unsigned int z) override { return zones[z].count; }
    zone_type GetZoneType(unsigned int z) override { return zones[z].type; }
    unsigned int GetZoneMatrixMapWidth(unsigned int) override { return 0; }
    unsigned int GetZoneMatrixMapHeight(unsigned int) override { return 0; }
    const unsigned int* GetZoneMatrixMapData(unsigned int) override { return nullptr; }
    void SetColor(unsigned int led, RGBColor c) override { if(led < colors.size()) colors[led] = c; }
    RGBColor GetColor(unsigned int led) override { return colors[led]; }
    unsigned int GetLEDCount() override { return colors.size(); }
    RGBColor* GetColorsPointer() override { return colors.data(); }
    void SetCustomMode() override { custom_mode_calls++; }
    void UpdateLEDs() override
    {
        updates++;
        if(echo == 0) { Signal(RGBCONTROLLER_UPDATE_REASON_UPDATELEDS); return; }   // local: synchronous signal
        std::lock_guard<std::mutex> g(qm); queue.push_back({clk::now(), colors});      // service: queued, no limit
    }
    void RegisterUpdateCallback(RGBControllerCallback cb, void* a) override { std::lock_guard<std::mutex> g(cbm); cbs.push_back(cb); args.push_back(a); }
    void UnregisterUpdateCallback(void* a) override
    {
        std::lock_guard<std::mutex> g(cbm);
        for(size_t i = 0; i < args.size(); i++) if(args[i] == a) { args.erase(args.begin() + i); cbs.erase(cbs.begin() + i); i--; }
    }
    void SignalUpdate(unsigned int r) override { Signal(r); }
#include "ctl_stubs.inc"
};

class FakeAPI : public OpenRGBPluginAPIInterface
{
public:
    std::vector<RGBControllerInterface*> list;
    nlohmann::json settings;
    bool quiet = false;
    void LogEntry(const char*, int, unsigned int, const char* fmt, ...) override
    {
        if(quiet) return;
        va_list a; va_start(a, fmt); printf("    [log] "); vprintf(fmt, a); printf("\n"); va_end(a); fflush(stdout);
    }
    std::vector<RGBControllerInterface*> GetRGBControllers() override { return list; }
    nlohmann::json GetSettings(std::string) override { return settings; }
    void SetSettings(std::string, nlohmann::json s) override { settings = s; }
    void SaveSettings() override {}
    filesystem::path GetConfigurationDirectory() override { return filesystem::current_path(); }
    std::vector<std::string> GetProfileList() override { return {}; }
#include "api_stubs.inc"
};

inline void Pump(int ms)
{
    QElapsedTimer t; t.start();
    while(t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 10);
}
