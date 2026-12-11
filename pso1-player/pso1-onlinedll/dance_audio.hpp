#pragma once

#include <fstream>
#include <xaudio2.h>
#include "face_mask.hpp"
#include "SDK/Settings_classes.hpp"
#include "SDK/SettingsListItem_classes.hpp"

#pragma comment(lib, "xaudio2.lib")

namespace PsoDanceAudio {
using namespace PsoLeagueHair;
using namespace PsoLeagueHairMenu;

inline IXAudio2* engine = nullptr;
inline IXAudio2MasteringVoice* output = nullptr;
inline IXAudio2SourceVoice* voice = nullptr;
inline std::vector<BYTE> samples;
inline int volume = -1;
inline int savedVolume = -1;
inline ULONGLONG saveAfter = 0;
inline PsoMask::WidgetRef volumeRow;
inline SDK::USlider* slider = nullptr;
inline SDK::UTextBlock* label = nullptr;
inline SDK::FSlateColor normalTextColor{};
inline SDK::FLinearColor normalBar{}, normalHandle{};
inline bool rowHovered = false;

inline auto SettingsPath() { return PsoMask::Settings().parent_path() / L"DanceAudio.ini"; }

inline void LoadVolume() {
    if (volume >= 0) return;
    const auto value = GetPrivateProfileIntW(L"Audio", L"DanceVolume", 100, SettingsPath().c_str());
    savedVolume = volume = value <= 100 ? static_cast<int>(value) : 100;
}

inline void Stop() {
    if (!voice) return;
    voice->DestroyVoice();
    voice = nullptr;
    samples.clear();
}

inline bool ReadWave(const std::filesystem::path& path, WAVEFORMATEX& format) {
    std::ifstream file(path, std::ios::binary);
    char header[12]{};
    if (!file.read(header, sizeof(header)) || std::memcmp(header, "RIFF", 4) ||
        std::memcmp(header + 8, "WAVE", 4)) return false;

    bool foundFormat = false;
    char id[4];
    DWORD size = 0;
    while (file.read(id, sizeof(id)) && file.read(reinterpret_cast<char*>(&size), sizeof(size))) {
        if (!std::memcmp(id, "fmt ", 4) && size >= 16) {
            if (!file.read(reinterpret_cast<char*>(&format), 16)) return false;
            foundFormat = true;
            file.seekg(static_cast<std::streamoff>(size - 16 + (size & 1)), std::ios::cur);
        } else if (!std::memcmp(id, "data", 4)) {
            if (!foundFormat || format.wFormatTag != WAVE_FORMAT_PCM || format.wBitsPerSample != 16 ||
                !format.nBlockAlign || !size || size > 64 * 1024 * 1024 || size % format.nBlockAlign) return false;
            samples.resize(size);
            return static_cast<bool>(file.read(reinterpret_cast<char*>(samples.data()), size));
        } else {
            file.seekg(static_cast<std::streamoff>(size) + (size & 1), std::ios::cur);
        }
    }
    return false;
}

inline void Prepare(const wchar_t* filename, bool loop) {
    if (!filename) return;
    Stop();
    LoadVolume();
    const auto path = PsoRelay::ExeDirectory() / L".." / L".." / L"Content" / L"Paks" / filename;
    WAVEFORMATEX format{};
    if (!ReadWave(path, format)) {
        samples.clear();
        PsoRelay::Diagnostic("EmoteAudio", "WAV_READ_FAILED");
        return;
    }
    if ((!engine && FAILED(XAudio2Create(&engine))) ||
        (!output && FAILED(engine->CreateMasteringVoice(&output))) ||
        FAILED(engine->CreateSourceVoice(&voice, &format))) {
        samples.clear();
        PsoRelay::Diagnostic("EmoteAudio", "VOICE_CREATE_FAILED");
        return;
    }
    XAUDIO2_BUFFER buffer{};
    buffer.Flags = XAUDIO2_END_OF_STREAM;
    buffer.AudioBytes = static_cast<UINT32>(samples.size());
    buffer.pAudioData = samples.data();
    buffer.LoopCount = loop ? XAUDIO2_LOOP_INFINITE : 0;
    if (FAILED(voice->SetVolume(volume / 100.0f)) ||
        FAILED(voice->SubmitSourceBuffer(&buffer))) {
        Stop();
        PsoRelay::Diagnostic("EmoteAudio", "WAV_PLAYBACK_FAILED");
    }
}

inline void Start() {
    if (voice && FAILED(voice->Start())) {
        Stop();
        PsoRelay::Diagnostic("EmoteAudio", "WAV_PLAYBACK_FAILED");
    }
}

inline SDK::USettingsListItem_C* FindVoiceRow(SDK::UPanelWidget* panel) {
    for (int i = 0; i < Count(panel); ++i) {
        auto* child = Child(panel, i);
        if (!child) continue;
        if (child->IsA(SDK::USettingsListItem_C::StaticClass())) {
            auto* item = static_cast<SDK::USettingsListItem_C*>(child);
            if (item->Slider && item->SliderName &&
                (item->ItemName.ToString().starts_with("Voice Chat Volume") ||
                 item->SliderName->Text.ToString().starts_with("Voice Chat Volume"))) return item;
        }
        if (child->IsA(SDK::UPanelWidget::StaticClass())) {
            if (auto* item = FindVoiceRow(static_cast<SDK::UPanelWidget*>(child))) return item;
        }
    }
    return nullptr;
}

inline void UpdateLabel() {
    const std::wstring text = L"Dance Volume " + std::to_wstring(volume) + L"%";
    SDK::Params::TextBlock_SetText value{};
    value.InText = SDK::UKismetTextLibrary::Conv_StringToText(SDK::FString(text.c_str()));
    Invoke(label, "TextBlock", "SetText", &value);
}

inline void Install(SDK::USettings_C* settings, SDK::USettingsListItem_C* reference) {
    auto* parent = Parent(reference);
    auto* border = static_cast<SDK::UBorder*>(Spawn(SDK::UBorder::StaticClass(), settings->WidgetTree));
    auto* row = static_cast<SDK::UHorizontalBox*>(Spawn(SDK::UHorizontalBox::StaticClass(), settings->WidgetTree));
    auto* text = static_cast<SDK::UTextBlock*>(Spawn(SDK::UTextBlock::StaticClass(), settings->WidgetTree));
    auto* control = static_cast<SDK::USlider*>(Spawn(SDK::USlider::StaticClass(), settings->WidgetTree));
    if (!parent || !border || !row || !text || !control) return;
    text->Font = reference->SliderName->Font;
    text->ColorAndOpacity = reference->SliderName->ColorAndOpacity;
    control->WidgetStyle = reference->Slider->WidgetStyle;
    control->SliderBarColor = reference->Slider->SliderBarColor;
    control->SliderHandleColor = reference->Slider->SliderHandleColor;
    control->IndentHandle = reference->Slider->IndentHandle;
    control->IsFocusable = true;
    control->StepSize = 0.01f;
    control->MinValue = 0.0f; control->MaxValue = 1.0f; control->Value = volume / 100.0f;
    SDK::FSlateChildSize fill{};
    fill.SizeRule = SDK::ESlateSizeRule::Fill;
    fill.Value = 1.0f;
    auto* textSlot = static_cast<SDK::UHorizontalBoxSlot*>(Add(row, text));
    auto* controlSlot = static_cast<SDK::UHorizontalBoxSlot*>(Add(row, control));
    if (!textSlot || !controlSlot) return;
    for (auto* slot : {textSlot, controlSlot}) {
        slot->Size = fill;
        slot->VerticalAlignment = SDK::EVerticalAlignment::VAlign_Center;
        slot->Padding = {0.0f, 6.0f, 0.0f, 6.0f};
    }
    textSlot->Padding.Left = 8.0f;
    SDK::Params::Border_SetPadding innerPadding{{5.0f, 0.0f, 5.0f, 0.0f}};
    Invoke(border, "Border", "SetPadding", &innerPadding);
    SDK::Params::Border_SetBrushColor clear{{0.0f, 0.0f, 0.22f, 0.0f}};
    Invoke(border, "Border", "SetBrushColor", &clear);
    if (!Add(border, row)) return;
    auto* slot = Add(parent, border);
    if (!slot) return;
    if (reference->Slot && slot->IsA(SDK::UScrollBoxSlot::StaticClass()) &&
        reference->Slot->IsA(SDK::UScrollBoxSlot::StaticClass())) {
        SDK::Params::ScrollBoxSlot_SetPadding padding{static_cast<SDK::UScrollBoxSlot*>(reference->Slot)->Padding};
        Invoke(slot, "ScrollBoxSlot", "SetPadding", &padding);
    }
    normalTextColor = text->ColorAndOpacity;
    normalBar = control->SliderBarColor;
    normalHandle = control->SliderHandleColor;
    rowHovered = false;
    volumeRow.Set(border);
    label = text;
    slider = control;
    UpdateLabel();
}

inline void Tick(SDK::UWorld* world) {
    LoadVolume();
    const auto now = GetTickCount64();
    if (volumeRow.Alive()) {
        SDK::Params::Widget_IsHovered hover{};
        if (Invoke(volumeRow.widget, "Widget", "IsHovered", &hover) && hover.ReturnValue != rowHovered) {
            rowHovered = hover.ReturnValue;
            SDK::Params::Border_SetBrushColor background{{0.0f, 0.0f, 0.22f, rowHovered ? 1.0f : 0.0f}};
            Invoke(volumeRow.widget, "Border", "SetBrushColor", &background);
            SDK::Params::TextBlock_SetColorAndOpacity foreground{normalTextColor};
            const SDK::FLinearColor white{1.0f, 1.0f, 1.0f, 1.0f};
            if (rowHovered) {
                foreground.InColorAndOpacity.SpecifiedColor = white;
                foreground.InColorAndOpacity.ColorUseRule = SDK::ESlateColorStylingMode::UseColor_Specified;
            }
            Invoke(label, "TextBlock", "SetColorAndOpacity", &foreground);
            SDK::Params::Slider_SetSliderBarColor bar{rowHovered ? white : normalBar};
            SDK::Params::Slider_SetSliderHandleColor handle{rowHovered ? white : normalHandle};
            Invoke(slider, "Slider", "SetSliderBarColor", &bar);
            Invoke(slider, "Slider", "SetSliderHandleColor", &handle);
        }
        SDK::Params::Slider_GetValue current{};
        const float value = Invoke(slider, "Slider", "GetValue", &current) && std::isfinite(current.ReturnValue)
            ? current.ReturnValue : volume / 100.0f;
        const int next = std::clamp(static_cast<int>(std::lround(value * 100.0f)), 0, 100);
        if (next != volume) {
            volume = next;
            if (voice) voice->SetVolume(volume / 100.0f);
            UpdateLabel();
            saveAfter = now + 300;
        }
    } else if (world) {
        static ULONGLONG nextDiscovery = 0;
        if (now >= nextDiscovery) {
            nextDiscovery = now + 500;
            SDK::Params::WidgetBlueprintLibrary_GetAllWidgetsOfClass find{};
            find.WorldContextObject = world;
            find.WidgetClass = SDK::USettings_C::StaticClass();
            if (Invoke(SDK::UWidgetBlueprintLibrary::GetDefaultObj(), "WidgetBlueprintLibrary", "GetAllWidgetsOfClass", &find)) {
                for (auto* widget : find.FoundWidgets) {
                    auto* settings = static_cast<SDK::USettings_C*>(widget);
                    if (!settings || !settings->AudioScrollBox) continue;
                    if (auto* reference = FindVoiceRow(settings->AudioScrollBox)) {
                        Install(settings, reference);
                        if (volumeRow.Alive()) break;
                    }
                }
            }
        }
    }
    if (savedVolume == volume || now < saveAfter) return;
    const auto path = SettingsPath();
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (!error && WritePrivateProfileStringW(L"Audio", L"DanceVolume", std::to_wstring(volume).c_str(), path.c_str()))
        savedVolume = volume;
    else
        saveAfter = now + 1000;
}
}
