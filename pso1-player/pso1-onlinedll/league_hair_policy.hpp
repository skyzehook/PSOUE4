#pragma once
namespace PsoLeagueHairPolicy {
inline constexpr int CustomStyle = 1000;
inline constexpr int Hair01 = 1001;
inline constexpr int Hair02 = 1002;

inline constexpr int FirstTintedStyle = 1003;
inline constexpr int TintCount = 7;

inline constexpr int RemovedStyle = FirstTintedStyle + 2;
inline constexpr int CustomCount = FirstTintedStyle - CustomStyle + TintCount;
inline bool Tinted(int style) { return style >= FirstTintedStyle && style < FirstTintedStyle + TintCount && style != RemovedStyle; }
inline bool PublicStyle(int style) { return style == Hair01 || style == Hair02 || Tinted(style); }
inline bool Selected(int style) { return style == CustomStyle || PublicStyle(style); }
}
