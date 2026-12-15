// SPDX-License-Identifier: MPL-2.0
// Warehouser Companion on Windows: the FM-1 over winmm (its USB-MIDI ports, by name), or the host simulator
// (app/build/host/warehouse-planet_host --serve, run in WSL) as a child process talking over its stdin / stdout.
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#include <windows.h>
#include <mmsystem.h>
#include <cstdio>
#include <cctype>
#include "link.h"

static std::string Utf8(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    return s;
}
static bool IsFm1(std::string n) {
    for (auto& c : n) c = (char)toupper((unsigned char)c);
    return n.find("WAREHOUSE") != std::string::npos || n.find("FM-1") != std::string::npos || n.find("FM1") != std::string::npos;
}

// ------------------------------------------------------------------ winmm ---
struct WinMidiLink : Link {
    HMIDIIN in = nullptr; HMIDIOUT out = nullptr;
    std::string name;
    SysexSplitter sp;
    MIDIHDR hdr[8]; std::vector<char> buf[8];
    std::mutex doneM; std::vector<MIDIHDR*> done;
    static void CALLBACK InProc(HMIDIIN, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR) {
        WinMidiLink* L = (WinMidiLink*)inst;
        if (msg == MIM_LONGDATA) {
            MIDIHDR* h = (MIDIHDR*)p1;
            if (h->dwBytesRecorded) L->sp.Feed((const uint8_t*)h->lpData, (int)h->dwBytesRecorded);
            std::lock_guard<std::mutex> g(L->doneM); L->done.push_back(h);
        }
    }
    void Recycle() {
        std::vector<MIDIHDR*> d;
        { std::lock_guard<std::mutex> g(doneM); d.swap(done); }
        for (MIDIHDR* h : d) { h->dwBytesRecorded = 0; midiInAddBuffer(in, h, sizeof(MIDIHDR)); }
    }
    bool Send(const Bytes& b) override {
        if (!out) return false;
        MIDIHDR h{}; std::vector<char> d(b.begin(), b.end());
        h.lpData = d.data(); h.dwBufferLength = (DWORD)d.size();
        if (midiOutPrepareHeader(out, &h, sizeof h) != MMSYSERR_NOERROR) return false;
        bool ok = midiOutLongMsg(out, &h, sizeof h) == MMSYSERR_NOERROR;
        for (int k = 0; ok && !(h.dwFlags & MHDR_DONE) && k < 2000; k++) Sleep(1);
        midiOutUnprepareHeader(out, &h, sizeof h);
        return ok;
    }
    bool Read(Bytes& o, int ms) override {
        Recycle();
        bool got = sp.Pop(o, ms);
        Recycle();
        return got;
    }
    std::string Name() override { return name; }
    ~WinMidiLink() override {
        if (in) { midiInStop(in); midiInReset(in); for (auto& h : hdr) midiInUnprepareHeader(in, &h, sizeof h); midiInClose(in); }
        if (out) { midiOutReset(out); midiOutClose(out); }
    }
};

std::vector<std::string> MidiPortNames() {
    std::vector<std::string> v;
    for (UINT i = 0; i < midiInGetNumDevs(); i++) { MIDIINCAPSW c{}; if (midiInGetDevCapsW(i, &c, sizeof c) == MMSYSERR_NOERROR) v.push_back("in: " + Utf8(c.szPname)); }
    for (UINT i = 0; i < midiOutGetNumDevs(); i++) { MIDIOUTCAPSW c{}; if (midiOutGetDevCapsW(i, &c, sizeof c) == MMSYSERR_NOERROR) v.push_back("out: " + Utf8(c.szPname)); }
    return v;
}

Link* OpenMidiLink(std::string& err) {
    WinMidiLink* L = new WinMidiLink();
    for (UINT i = 0; i < midiOutGetNumDevs() && !L->out; i++) {
        MIDIOUTCAPSW c{};
        if (midiOutGetDevCapsW(i, &c, sizeof c) != MMSYSERR_NOERROR || !IsFm1(Utf8(c.szPname))) continue;
        MMRESULT r = midiOutOpen(&L->out, i, 0, 0, CALLBACK_NULL);
        if (r != MMSYSERR_NOERROR) { L->out = nullptr; err = Utf8(c.szPname) + ": " + (r == MMSYSERR_ALLOCATED ? "another program has it open" : "did not open"); }
        else L->name = Utf8(c.szPname);
    }
    for (UINT i = 0; i < midiInGetNumDevs() && !L->in; i++) {
        MIDIINCAPSW c{};
        if (midiInGetDevCapsW(i, &c, sizeof c) != MMSYSERR_NOERROR || !IsFm1(Utf8(c.szPname))) continue;
        if (midiInOpen(&L->in, i, (DWORD_PTR)WinMidiLink::InProc, (DWORD_PTR)L, CALLBACK_FUNCTION) != MMSYSERR_NOERROR) { L->in = nullptr; continue; }
        for (int k = 0; k < 8; k++) {
            L->buf[k].assign(8192, 0);
            L->hdr[k] = MIDIHDR{}; L->hdr[k].lpData = L->buf[k].data(); L->hdr[k].dwBufferLength = 8192;
            midiInPrepareHeader(L->in, &L->hdr[k], sizeof(MIDIHDR));
            midiInAddBuffer(L->in, &L->hdr[k], sizeof(MIDIHDR));
        }
        midiInStart(L->in);
    }
    if (!L->in || !L->out) {
        if (err.empty()) err = "no FM-1 found: plug it in with USB (its ports are called WAREHOUSE PLANET)";
        delete L; return nullptr;
    }
    return L;
}

// -------------------------------------------------------------- the simulator ---
struct SimLink : Link {
    HANDLE pin = nullptr, pout = nullptr; PROCESS_INFORMATION pi{};
    std::mutex m; std::deque<Bytes> q; std::string rbuf; bool dead = false;
    std::string ReadLine() {
        for (;;) {
            size_t nl = rbuf.find('\n');
            if (nl != std::string::npos) { std::string s = rbuf.substr(0, nl); rbuf.erase(0, nl + 1); if (!s.empty() && s.back() == '\r') s.pop_back(); return s; }
            char b[4096]; DWORD n = 0;
            if (!ReadFile(pout, b, sizeof b, &n, nullptr) || !n) { dead = true; return "fail eof"; }
            rbuf.append(b, n);
        }
    }
    std::string Exchange(const std::string& line) {   // (locked) a line in, its answer out; SysEx frames queued
        std::string w = line + "\n", outTxt; DWORD n;
        if (dead || !WriteFile(pin, w.data(), (DWORD)w.size(), &n, nullptr)) { dead = true; return "fail"; }
        for (;;) {
            std::string s = ReadLine();
            if (s.rfind("sx ", 0) == 0) {
                Bytes b; for (size_t i = 3; i + 1 < s.size(); i += 2) b.push_back((uint8_t)strtoul(s.substr(i, 2).c_str(), nullptr, 16));
                q.push_back(b); continue;
            }
            outTxt += s + "\n";
            if (s.rfind("ok", 0) == 0 || s.rfind("  ok", 0) == 0 || s.rfind("FAIL", 0) == 0 || s.rfind("fail", 0) == 0) return outTxt;
        }
    }
    bool Send(const Bytes& b) override {
        std::lock_guard<std::mutex> g(m);
        std::string h = "sx "; char t[4];
        for (uint8_t c : b) { snprintf(t, sizeof t, "%02X", c); h += t; }
        std::string w = h + "\n"; DWORD n;
        return !dead && WriteFile(pin, w.data(), (DWORD)w.size(), &n, nullptr);
    }
    bool Read(Bytes& o, int ms) override {
        std::lock_guard<std::mutex> g(m);
        for (int k = 0; q.empty() && k < 1 + ms / 20 && !dead; k++) Exchange("run 5");
        if (q.empty()) return false;
        o = q.front(); q.pop_front(); return true;
    }
    std::string Cmd(const std::string& line) override { std::lock_guard<std::mutex> g(m); return Exchange(line); }
    std::string Name() override { return "SIMULATOR"; }
    bool Alive() override { return !dead; }
    ~SimLink() override {
        DWORD n; std::string w = "quit\n";
        if (pin) { WriteFile(pin, w.data(), (DWORD)w.size(), &n, nullptr); CloseHandle(pin); }
        if (pi.hProcess) { if (WaitForSingleObject(pi.hProcess, 2000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 0); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
        if (pout) CloseHandle(pout);
    }
};

Link* OpenSimLink(const std::string& cmdline, std::string& err) {
    SECURITY_ATTRIBUTES sa{ sizeof sa, nullptr, TRUE };
    HANDLE inR, inW, outR, outW;
    if (!CreatePipe(&inR, &inW, &sa, 0) || !CreatePipe(&outR, &outW, &sa, 0)) { err = "no pipes"; return nullptr; }
    SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW; si.wShowWindow = 0; /* SW_HIDE */
    si.hStdInput = inR; si.hStdOutput = outW; si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    SimLink* L = new SimLink();
    std::vector<char> cl(cmdline.begin(), cmdline.end()); cl.push_back(0);
    if (!CreateProcessA(nullptr, cl.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &L->pi)) {
        err = "the simulator did not start: " + cmdline; delete L; CloseHandle(inR); CloseHandle(inW); CloseHandle(outR); CloseHandle(outW); return nullptr;
    }
    CloseHandle(inR); CloseHandle(outW);
    L->pin = inW; L->pout = outR;
    std::string r = L->Cmd("run 700");                // (its boot)
    if (L->dead) { err = "the simulator stopped: " + r; delete L; return nullptr; }
    return L;
}
