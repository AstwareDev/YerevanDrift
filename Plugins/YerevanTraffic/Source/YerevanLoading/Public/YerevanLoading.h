#pragma once
#include "CoreMinimal.h"

/** The loading screen: a picture from the game, the name of the game, whose hollow DRIFT fills up while it loads, and the per cent. YerevanMenu goes on with the same picture and letters and then fades. Pictures: tools/hud/logo.py. */
struct FYerevanLoading
{
	/** The picture of this start; another one every time. */
	static YEREVANLOADING_API FString Picture();
	/** How far the loading is, 0..1: time gone, measured against the time the last start took. */
	static YEREVANLOADING_API float Done();
	/** Seconds since the loading screen came up. */
	static YEREVANLOADING_API float Age();
	/** What the line at the bottom says now. */
	static YEREVANLOADING_API FString Tip();
	/** The menu is there: remembers how long it took. */
	static YEREVANLOADING_API void Finished();
	/** Where things stand, in units of 1/1080 of the height; LogoW x LogoH: its size, FillX, FillY: how much of it (right, top) belongs to DRIFT. */
	static constexpr float LogoW = 760, LogoRatio = 402.f / 1323, LogoUp = 350, FillX = 1, FillY = .408f, LineH = 4, LineUp = 64;
	static float Margin(float Wide) { return FMath::Max(96.f, (Wide - 2200) / 2); }
	static float Scale(float X, float Y) { return FMath::Min(Y / 1080, X / 1600); }
	/** The picture comes nearer, slowly. */
	static float Zoom() { return 1 + .05f * (1 - FMath::Exp(-Age() / 30)); }
};
