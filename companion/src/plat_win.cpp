// SPDX-License-Identifier: MPL-2.0
// Warehouser Companion on Windows: where the exe is, and the open-file dialog (kept apart from raylib's names).
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#include <string>
#include <filesystem>
std::string ExeDir() { char b[1024]; GetModuleFileNameA(nullptr, b, sizeof b); return std::filesystem::path(b).parent_path().string(); }
bool OpenFileDialog(int kind, std::string& path) {
    char file[1024] = "";
    OPENFILENAMEA o{}; o.lStructSize = sizeof o;
    o.lpstrFilter = kind >= 3 ? "Photos of cards\0*.jpg;*.jpeg;*.png;*.bmp\0\0" : kind == 1 ? "PNG pictures\0*.png\0\0" : kind == 2 ? "Pure Data patches, SuperCollider code\0*.pd;*.scd;*.sc\0\0" : "WAV sounds\0*.wav\0\0";
    o.lpstrFile = file; o.nMaxFile = sizeof file;
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameA(&o)) return false;
    path = file; return true;
}
#endif
