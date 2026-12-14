#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <vector>
static std::atomic<int> liveStrings{0};
class String {
    std::string value;
public:
    String() { ++liveStrings; }
    String(const char *s) : value(s ? s : "") { ++liveStrings; }
    String(const std::string &s) : value(s) { ++liveStrings; }
    String(int n) : value(std::to_string(n)) { ++liveStrings; }
    String(size_t n) : value(std::to_string(n)) { ++liveStrings; }
    String(const String &s) : value(s.value) { ++liveStrings; }
    String(String &&s) noexcept : value(std::move(s.value)) { ++liveStrings; }
    ~String() { --liveStrings; }
    String &operator=(const String &) = default;
    String &operator=(String &&) = default;
    String &operator+=(const String &s) { value += s.value; return *this; }
    const char *c_str() const { return value.c_str(); }
    bool operator==(const String &s) const { return value == s.value; }
    bool contains(const char *s) const { return value.find(s) != std::string::npos; }
    friend String operator+(const String &a, const String &b) { return String(a.value + b.value); }
};
using StaticSemaphore_t = std::mutex;
using SemaphoreHandle_t = std::mutex *;
constexpr int portMAX_DELAY = -1;
static SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *p) { return p; }
static void xSemaphoreTake(SemaphoreHandle_t p, int) { p->lock(); }
static void xSemaphoreGive(SemaphoreHandle_t p) { p->unlock(); }
#include "option.inc"
#include "scope.h"
bool requestRemoteMenuOption(int index, String *label = nullptr);
#ifdef BASELINE
#include "baseline.inc"
#else
#include "candidate.inc"
#endif
static std::atomic<int> checks{0}, failures{0};
static void expect(bool ok, const char *label) {
    ++checks;
    if (!ok) {
        const int n = ++failures;
        if (n <= 30) std::cerr << "FAIL " << label << '\n';
    }
}
static std::vector<Option> items() {
    return {
        {"enabled - synthetic long label to own heap storage", []() {}},
        {"disabled - synthetic long label to own heap storage", []() {}, false, nullptr, nullptr, false, false},
        {"Arabic label - \"اختبار الواجهة\"", []() {}},
    };
}
static void basicAndNested() {
    const auto list = items();
    const int before = liveStrings.load();
    {
        RemoteMenuScope parent(list, 0, "parent menu title", 0);
        expect(liveStrings == before + 4, "parent owns only labels and title");
        expect(getOptionsListText().contains("parent menu title"), "parent visible");
        String label;
        expect(requestRemoteMenuOption(2, &label), "enabled selection accepted");
        expect(label == list[2].label, "selected UTF8 label preserved");
        expect(parent.takeSelection() == 2 && parent.takeSelection() == -1, "selection consumed once");
        expect(!requestRemoteMenuOption(-1) && !requestRemoteMenuOption(3) && !requestRemoteMenuOption(1), "invalid and disabled selection rejected");
        parent.updateIndex(2);
        expect(getOptionsListText().contains(">2 - Arabic label"), "active index changes");
        parent.suspend();
        expect(liveStrings == before + 1, "suspend immediately destroys owned strings");
        expect(getOptionsListText() == "No active menu\n", "suspended parent hidden");
        parent.suspend(); parent.updateIndex(1);
        expect(parent.takeSelection() == -1, "suspension terminal and idempotent");
        {
            RemoteMenuScope child(list, 1, "child menu title", 0);
            parent.suspend();
            expect(getOptionsListText().contains("child menu title"), "repeated parent suspend preserves child");
            expect(requestRemoteMenuOption(0) && child.takeSelection() == 0, "child remains selectable");
            child.suspend();
            expect(liveStrings == before + 1, "nested snapshots released during callbacks");
        }
    }
    expect(liveStrings == before, "destructors return String ownership to baseline");
    expect(activeRemoteMenu == nullptr, "nothing left active");

    auto parent = std::make_unique<RemoteMenuScope>(list,uint8_t{0},"parent",0);
    parent->suspend();
    {
        RemoteMenuScope child(list,1,"child survives parent destructor",0);
        parent.reset();
        expect(getOptionsListText().contains("child survives"), "parent destructor cannot detach child");
        expect(requestRemoteMenuOption(2) && child.takeSelection() == 2, "child selection after parent destruction");
    }
    expect(liveStrings == before && activeRemoteMenu == nullptr, "nested dynamic destruction releases all state");

    // Even an unsuspended older scope must not remove a later active scope.
    auto older = std::make_unique<RemoteMenuScope>(list,uint8_t{0},"older",0);
    {
        RemoteMenuScope newer(list,1,"newer",0);
        older.reset();
        expect(getOptionsListText().contains("newer"), "older destruction preserves current scope");
    }
    expect(liveStrings == before, "older and newer snapshots freed");
}
static void readersBlockRelease() {
    const auto list = items();
    const int before = liveStrings.load();
    RemoteMenuScope scope(list,0,"held reader",0);
    std::atomic<bool> entered{false}, completed{false};
    std::thread closer;
    {
        RemoteMenuLock reader;
        const auto *state = activeRemoteMenu;
        closer = std::thread([&] { entered = true; scope.suspend(); completed = true; });
        while (!entered.load()) std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        expect(!completed.load(), "suspend waits for reader lock");
        expect(state && state->title == "held reader" && state->entries.size() == 3, "held snapshot remains valid until reader exits");
    }
    closer.join();
    expect(completed && activeRemoteMenu == nullptr, "release completes after last held reader");
    expect(liveStrings == before, "release destroys snapshot before scope destructor");
}
static void concurrentReadersAndSelections() {
    const auto list = items();
    const int before = liveStrings.load();
    std::atomic<bool> go{false};
    std::vector<std::thread> workers;
    for (int n = 0; n < 4; ++n) workers.emplace_back([&] {
        while (!go.load()) std::this_thread::yield();
        for (int k = 0; k < 1500; ++k) {
            String snapshot = getOptionsListText();
            expect(snapshot == "No active menu\n" || snapshot.contains("stress menu"), "reader sees whole valid snapshot");
            String label;
            if (requestRemoteMenuOption(2, &label)) expect(label == list[2].label, "concurrent accepted label preserved");
            expect(!requestRemoteMenuOption(1), "disabled selection always refused");
        }
    });
    go = true;
    for (int k = 0; k < 500; ++k) {
        RemoteMenuScope scope(list,0,"stress menu",0);
        scope.updateIndex(k % 3);
        const int selection = scope.takeSelection();
        expect(selection == -1 || selection == 2, "only requested valid selection consumed");
        scope.suspend();
        expect(scope.takeSelection() == -1, "released scope ignores pending selection");
    }
    for (auto &thread : workers) thread.join();
    expect(liveStrings == before, "concurrent readers retain no strings");
    expect(activeRemoteMenu == nullptr, "concurrent scope lifetime ends detached");
}
int main() {
    for (int n = 0; n < 20; ++n) basicAndNested();
    readersBlockRelease();
    concurrentReadersAndSelections();
    expect(liveStrings == 0, "all String instances destroyed");
    std::cout << "{\"checks\":" << checks << ",\"failures\":" << failures << "}\n";
    return failures ? 1 : 0;
}
