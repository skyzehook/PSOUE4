#pragma once
#include <Windows.h>
#include <fstream>
#include <filesystem>
#include <vector>
#include <cstring>
#include "SDK/SP_Character_classes.hpp"

namespace PsoStaminaProbe {

struct ScriptView { unsigned char* data; int count; int capacity; };
inline int CopyScript(SDK::UFunction* fn, unsigned char* out, int capacity) {
    __try {
        const unsigned char* selected = nullptr;
        int size = 0;
        for (size_t offset = 0x60; offset <= 0xA0; offset += 8) {
            const auto* a = reinterpret_cast<const ScriptView*>(reinterpret_cast<const unsigned char*>(fn) + offset);
            if (!a->data || a->count < 2 || a->count > capacity || a->capacity < a->count ||
                a->capacity > 4 * 1024 * 1024 || a->data[a->count - 1] != 0x53) continue;
            if (selected && selected != a->data) return 0;
            selected = a->data; size = a->count;
        }
        if (!selected) return 0;
        std::memcpy(out, selected, static_cast<size_t>(size));
        return size;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

inline void Tick(const wchar_t* role) {
    static bool done = false;
    static ULONGLONG next = 0;
    if (done || GetTickCount64() < next) return;
    next = GetTickCount64() + 5000;
    auto* type = SDK::ASP_Character_C::StaticClass();
    if (!type) return;
    try {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&Tick), &module)) return;
        wchar_t modulePath[32768]{};
        const DWORD length = GetModuleFileNameW(module, modulePath, 32768);
        if (!length || length >= 32768) return;
        auto directory = std::filesystem::path(modulePath).parent_path() /
            (std::wstring(L"PSO-stamina-dump-") + role + L"-" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::create_directories(directory);
        std::vector<unsigned char> data(1024 * 1024);
        const char* functions[] = {"StaminaTick", "SubtractAbilityStamina", "ResetStaminaClient",
            "ReceiveTick", "ExecuteUbergraph_SP_Character"};
        bool haveTick = false;
        std::ofstream report(directory / "functions.txt", std::ios::trunc);
        if (!report) return;
        report << "Read-only stamina diagnostic; consumption/regen have NOT been modified.\n";
        for (const auto* name : functions) {
            auto* fn = type->GetFunction("SP_Character_C", name);
            const int size = fn ? CopyScript(fn, data.data(), static_cast<int>(data.size())) : 0;
            report << name << " bytes=" << size << '\n';
            if (!size) continue;
            std::ofstream binary(directory / (std::string(name) + ".bin"), std::ios::binary | std::ios::trunc);
            if (!binary) continue;
            binary.write(reinterpret_cast<const char*>(data.data()), size);
            if (binary && std::strcmp(name, "StaminaTick") == 0) haveTick = true;
        }
        done = haveTick;
    } catch (...) {

    }
}
}
