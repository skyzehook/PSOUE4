#pragma once
#include <Windows.h>
#include "SDK/Engine_classes.hpp"
#include "SDK/SP_Character_classes.hpp"
#include "stamina_balance_policy.hpp"

namespace PsoStaminaBalance {
struct ScriptView { unsigned char* data; int count; int capacity; };
inline unsigned char* Probe(SDK::UFunction* fn, std::size_t offset, int expected) {
    __try {
        const auto* a = reinterpret_cast<const ScriptView*>(reinterpret_cast<const unsigned char*>(fn) + offset);
        if (!a->data || a->count != expected || a->capacity < a->count ||
            a->capacity > 4 * 1024 * 1024 || a->data[a->count-1] != 0x53) return nullptr;
        return a->data;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
inline unsigned char* Script(SDK::UFunction* fn, int expected) {
    if (!fn) return nullptr;
    unsigned char* found = nullptr;
    for (std::size_t offset = 0x60; offset <= 0xA0; offset += 8) {
        auto* candidate = Probe(fn, offset, expected);
        if (!candidate) continue;
        if (found && found != candidate) return nullptr;
        found = candidate;
    }
    return found;
}
inline bool CheckedApply(unsigned char* graph, const unsigned char* event,
    const PsoStaminaPolicy::Bindings* bindings) {
    __try {
        return PsoStaminaPolicy::EntryMatches(event,18) &&
            PsoStaminaPolicy::Apply(graph,PsoStaminaPolicy::ScriptSize,*bindings);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline SDK::FProperty* StaminaField(SDK::UClass* type) {
    for (auto* cls = static_cast<SDK::UStruct*>(type); cls; cls = cls->SuperStruct) {
        unsigned count = 0;
        for (auto* f = cls->ChildProperties; f && count++ < 4096; f = f->Next) {
            if (f->Name.ToString() != "Stamina") continue;
            auto* property = static_cast<SDK::FProperty*>(f);
            if (property->Offset != offsetof(SDK::ASP_Character_C,Stamina) ||
                property->ElementSize != sizeof(float) || property->ArrayDim != 1) return nullptr;
            return property;
        }
    }
    return nullptr;
}
inline void Tick() {

    static ULONGLONG next = 0;
    if (GetTickCount64() < next) return;
    next = GetTickCount64() + 5000;
    auto* type = SDK::ASP_Character_C::StaticClass();
    if (!type) { PsoRelay::Diagnostic("StaminaBalance","WAITING_CHARACTER_CLASS"); return; }
    auto* math = SDK::UKismetMathLibrary::StaticClass();
    auto* gameplay = SDK::UGameplayStatics::StaticClass();
    auto* stamina = StaminaField(type);
    if (!math || !gameplay || !stamina) {
        PsoRelay::Diagnostic("StaminaBalance","FIELD_OR_LIBRARY_MISMATCH_NO_WRITE"); return;
    }
    const PsoStaminaPolicy::Bindings bindings{
        reinterpret_cast<std::uint64_t>(stamina),
        reinterpret_cast<std::uint64_t>(gameplay->GetFunction("GameplayStatics","GetWorldDeltaSeconds")),
        reinterpret_cast<std::uint64_t>(math->GetFunction("KismetMathLibrary","Multiply_FloatFloat")),
        reinterpret_cast<std::uint64_t>(math->GetFunction("KismetMathLibrary","Subtract_FloatFloat")),
        reinterpret_cast<std::uint64_t>(math->GetFunction("KismetMathLibrary","Add_FloatFloat")),
        reinterpret_cast<std::uint64_t>(math->GetFunction("KismetMathLibrary","FClamp"))
    };
    auto* graph = Script(type->GetFunction("SP_Character_C","ExecuteUbergraph_SP_Character"),52644);
    auto* event = Script(type->GetFunction("SP_Character_C","StaminaTick"),18);
    const bool applied = graph && event && CheckedApply(graph,event,&bindings);
    PsoRelay::Diagnostic("StaminaBalance",applied ? "APPLIED_DRAIN_0.95_REGEN_1.05" : "SCRIPT_MISMATCH_NO_WRITE");
}
}
