// SPDX-License-Identifier: MPL-2.0
// Warehouser Companion: the FM-1's companion services (fm1-base docs/COMPANION.md) over a link: USB-MIDI SysEx on
// Windows (winmm) and Android (android.media.midi), or the host simulator (warehouse-planet_host --serve) on the PC.
// Requests run one at a time on a worker thread; the UI gets each job's result back on its own thread.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <deque>
#include <mutex>
#include <thread>
#include <atomic>
#include <functional>
#include <condition_variable>
#include <chrono>

using Bytes = std::vector<uint8_t>;

// ------------------------------------------------------------------ links ---
struct Link {
    virtual ~Link() {}
    virtual bool Send(const Bytes& sysex) = 0;                 // F0 .. F7
    virtual bool Read(Bytes& sysex, int timeout_ms) = 0;       // one whole F0 .. F7, or false
    virtual std::string Name() = 0;
    virtual bool Alive() { return true; }
    virtual std::string Cmd(const std::string&) { return ""; } // the simulator's own commands (tests)
};

// a SysEx byte stream cut into whole messages (the MIDI drivers hand pieces)
struct SysexSplitter {
    Bytes cur; bool in = false;
    std::mutex m; std::condition_variable cv; std::deque<Bytes> q;
    void Feed(const uint8_t* b, int n) {
        for (int i = 0; i < n; i++) {
            uint8_t c = b[i];
            if (c == 0xF0) { cur.clear(); cur.push_back(c); in = true; }
            else if (!in) continue;
            else if (c == 0xF7) { cur.push_back(c); in = false; { std::lock_guard<std::mutex> l(m); q.push_back(cur); } cv.notify_one(); }
            else if (c >= 0xF8) continue;                           // real time inside a SysEx: not its
            else if (c & 0x80) in = false;                          // cut short
            else cur.push_back(c);
        }
    }
    bool Pop(Bytes& out, int timeout_ms) {
        std::unique_lock<std::mutex> l(m);
        if (!cv.wait_for(l, std::chrono::milliseconds(timeout_ms), [&] { return !q.empty(); })) return false;
        out = std::move(q.front()); q.pop_front(); return true;
    }
};

Link* OpenSimLink(const std::string& cmdline, std::string& err);           // PC only (link_win.cpp)
Link* OpenMidiLink(std::string& err);                                        // the FM-1 by its port's name
std::vector<std::string> MidiPortNames();

// ---------------------------------------------------------------- framing ---
inline Bytes Pack7(const Bytes& d) {
    Bytes o; uint32_t acc = 0; int nb = 0;
    for (uint8_t b : d) { acc |= (uint32_t)b << nb; nb += 8; while (nb >= 7) { o.push_back(acc & 0x7F); acc >>= 7; nb -= 7; } }
    if (nb) o.push_back(acc & 0x7F);
    return o;
}
inline Bytes Unpack7(const uint8_t* s, size_t n) {
    Bytes o; uint32_t acc = 0; int nb = 0;
    for (size_t i = 0; i < n; i++) { acc |= (uint32_t)(s[i] & 0x7F) << nb; nb += 7; while (nb >= 8) { o.push_back(acc & 0xFF); acc >>= 8; nb -= 8; } }
    return o;
}
inline Bytes Frame(uint8_t cmd, const Bytes& body) {
    Bytes u = { 0x00, 0x59, cmd, (uint8_t)(body.size() & 0xFF), (uint8_t)(body.size() >> 8 & 0xFF), (uint8_t)(body.size() >> 16) };
    uint32_t sum = 0; for (uint8_t b : body) sum += b;
    u.insert(u.end(), body.begin(), body.end()); u.push_back((uint8_t)(~sum & 0xFF));
    Bytes o = { 0xF0 }; Bytes p = Pack7(u); o.insert(o.end(), p.begin(), p.end()); o.push_back(0xF7);
    return o;
}
inline bool Deframe(const Bytes& pkt, uint8_t& cmd, Bytes& body) {
    if (pkt.size() < 3 || pkt.front() != 0xF0 || pkt.back() != 0xF7) return false;
    Bytes u = Unpack7(pkt.data() + 1, pkt.size() - 2);
    if (u.size() < 7 || u[0] != 0 || u[1] != 0x59) return false;
    size_t n = u[3] | u[4] << 8 | u[5] << 16;
    if (u.size() < n + 7) return false;
    uint32_t sum = 0; for (size_t i = 0; i < n; i++) sum += u[6 + i];
    if ((~sum & 0xFF) != u[6 + n]) return false;
    cmd = u[2]; body.assign(u.begin() + 6, u.begin() + 6 + n);
    return true;
}
inline uint32_t Crc32(const uint8_t* p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = c & 1 ? (c >> 1) ^ 0xEDB88320u : c >> 1; }
    return ~c;
}
template <class T> inline void Put(Bytes& b, T v) { for (size_t i = 0; i < sizeof(T); i++) b.push_back((uint8_t)((uint64_t)v >> (8 * i))); }
inline uint32_t Get32(const Bytes& b, size_t at) { return at + 4 <= b.size() ? b[at] | b[at + 1] << 8 | b[at + 2] << 16 | (uint32_t)b[at + 3] << 24 : 0; }
inline uint16_t Get16(const Bytes& b, size_t at) { return at + 2 <= b.size() ? (uint16_t)(b[at] | b[at + 1] << 8) : 0; }

// ---------------------------------------------------------------- the client ---
struct FileInfo { int index = 0; std::string name; int kind = 0, flags = 0; uint32_t size = 0, room = 0; };
struct DevInfo { int version = 0; uint32_t services = 0; std::string identity, name, appVersion, extras; int files = 0; };
static const char* const STATUS_TXT[] = { "ok", "busy: stop PLAY first", "no such file", "not allowed", "out of range",
    "CRC-32 mismatch", "the flash refused it", "out of order", "malformed", "unknown operation" };

struct Client {
    Link* link = nullptr;
    std::string err;
    int timeout = 1500, tries = 3;
    bool Request(uint8_t cmd, const Bytes& body, Bytes& ans, std::function<bool(const Bytes&)> match = nullptr) {
        for (int t = 0; t < tries; t++) {
            if (!link->Send(Frame(cmd, body))) { err = "the connection is lost"; return false; }
            auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout);
            Bytes pkt;
            while (std::chrono::steady_clock::now() < end) {
                int left = (int)std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now()).count();
                if (!link->Read(pkt, left > 0 ? left : 1)) break;
                uint8_t c; Bytes b;
                if (!Deframe(pkt, c, b) || c != cmd) continue;
                if (match && !match(b)) continue;
                ans = b; return true;
            }
        }
        err = "no answer (is it the Warehouser firmware?)";
        return false;
    }
    bool Hello(DevInfo& d) {
        Bytes a;
        if (!Request(0x60, {}, a) || a.size() < 13) return false;
        d.version = a[0]; d.services = Get32(a, 1); d.files = Get16(a, 9);
        size_t at = 13; std::string* s[4] = { &d.identity, &d.name, &d.appVersion, &d.extras };
        for (auto* p : s) { while (at < a.size() && a[at]) p->push_back((char)a[at++]); at++; }
        return true;
    }
    bool FileOp(uint8_t op, int i, const Bytes& extra, int& st, Bytes& rest) {
        Bytes b = { op }; Put<uint16_t>(b, (uint16_t)i); b.insert(b.end(), extra.begin(), extra.end());
        Bytes a;
        if (!Request(0x61, b, a, [&](const Bytes& x) { return x.size() >= 4 && x[0] == op && Get16(x, 2) == i; })) return false;
        st = a[1]; rest.assign(a.begin() + 4, a.end());
        return true;
    }
    bool Fail(int st, const std::string& what) { err = what + ": " + (st < 10 ? STATUS_TXT[st] : std::to_string(st)); return false; }
    bool Files(std::vector<FileInfo>& out) {
        out.clear();
        for (int i = 0, count = 1; i < count; i++) {
            int st; Bytes r;
            if (!FileOp(0, i, {}, st, r)) return false;
            count = Get16(r, 0);
            if (st) break;
            FileInfo f; f.index = i; f.kind = r[2]; f.flags = r[3]; f.size = Get32(r, 4); f.room = Get32(r, 8);
            for (size_t k = 12; k < r.size() && r[k]; k++) f.name.push_back((char)r[k]);
            out.push_back(f);
        }
        return true;
    }
    bool Read(int i, Bytes& data, std::function<void(float)> prog = nullptr) {
        int st; Bytes r;
        if (!FileOp(2, i, {}, st, r)) return false;
        if (st) return Fail(st, "sum");
        uint32_t size = Get32(r, 0), crc = Get32(r, 4);
        data.clear();
        while (data.size() < size) {
            Bytes q; Put<uint32_t>(q, (uint32_t)data.size()); Put<uint16_t>(q, 256);
            if (!FileOp(1, i, q, st, r)) return false;
            if (st) return Fail(st, "read");
            if (r.size() <= 4) { err = "read: nothing came"; return false; }
            if (Get32(r, 0) == data.size()) data.insert(data.end(), r.begin() + 4, r.end());
            if (prog) prog((float)data.size() / (float)size);
        }
        if (Crc32(data.data(), data.size()) != crc) { err = "read: the CRC-32 differs"; return false; }
        return true;
    }
    bool Write(int i, const Bytes& data, std::function<void(float)> prog = nullptr) {
        int st; Bytes r, q;
        Put<uint32_t>(q, (uint32_t)data.size()); Put<uint32_t>(q, Crc32(data.data(), data.size()));
        if (!FileOp(3, i, q, st, r)) return false;
        if (st) return Fail(st, "begin");
        uint32_t nxt = Get32(r, 0);
        while (nxt < data.size()) {
            Bytes d; Put<uint32_t>(d, nxt);
            size_t k = std::min<size_t>(512, data.size() - nxt);
            d.insert(d.end(), data.begin() + nxt, data.begin() + nxt + k);
            if (!FileOp(4, i, d, st, r)) return false;
            if ((st && st != 7) || r.size() < 4) return Fail(st, "data");
            nxt = Get32(r, 0);
            if (prog) prog((float)nxt / (float)data.size());
        }
        if (!FileOp(5, i, {}, st, r)) return false;
        if (st) return Fail(st, "commit");
        return true;
    }
    bool Delete(int i) {
        int st; Bytes r;
        if (!FileOp(6, i, {}, st, r)) return false;
        return st ? Fail(st, "delete") : true;
    }
};

// ---------------------------------------------------------------- the worker ---
// jobs run in order on their own thread; each one's ending runs back on the UI thread (Pump)
struct Worker {
    struct Job { std::string what; std::function<bool(Client&, std::string&)> run; std::function<void(bool, const std::string&)> done; };
    Client cl;
    std::thread th;
    std::mutex m; std::condition_variable cv;
    std::deque<Job> jobs;
    std::deque<std::function<void()>> back;
    std::atomic<bool> stop{ false }, busy{ false };
    std::atomic<float> progress{ 0 };
    std::string now;                        // the job running (for the status line)
    void Start(Link* l) { cl.link = l; stop = false; th = std::thread([this] { Loop(); }); }
    void Stop() {
        { std::lock_guard<std::mutex> g(m); stop = true; jobs.clear(); }
        cv.notify_all();
        if (th.joinable()) th.join();
    }
    void Add(const std::string& what, std::function<bool(Client&, std::string&)> run, std::function<void(bool, const std::string&)> done) {
        { std::lock_guard<std::mutex> g(m); jobs.push_back({ what, run, done }); }
        cv.notify_one();
    }
    int Pending() { std::lock_guard<std::mutex> g(m); return (int)jobs.size() + (busy ? 1 : 0) + (int)back.size(); }
    std::string Now() { std::lock_guard<std::mutex> g(m); return now; }
    void Loop() {
        for (;;) {
            Job j;
            {
                std::unique_lock<std::mutex> l(m);
                cv.wait(l, [&] { return stop || !jobs.empty(); });
                if (stop) return;
                j = jobs.front(); jobs.pop_front(); busy = true; now = j.what;
            }
            std::string msg; progress = 0;
            bool ok = j.run(cl, msg);
            if (!ok && msg.empty()) msg = cl.err;
            {
                std::lock_guard<std::mutex> g(m);
                busy = false; now.clear();
                auto done = j.done;
                back.push_back([done, ok, msg] { if (done) done(ok, msg); });
            }
        }
    }
    void Pump() {                           // the UI thread, every frame
        std::deque<std::function<void()>> b;
        { std::lock_guard<std::mutex> g(m); b.swap(back); }
        for (auto& f : b) f();
    }
};
