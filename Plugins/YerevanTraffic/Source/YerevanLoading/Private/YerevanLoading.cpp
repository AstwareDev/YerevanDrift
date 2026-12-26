#include "YerevanLoading.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "MoviePlayer.h"
#include "Widgets/SLeafWidget.h"

namespace
{
	double Began = 0, Shown = 0; float Usual = 60; int32 Which = 0;  // seconds from the start of this module to the menu; number of this start
	const TCHAR* Section = TEXT("YerevanDrift");
	const TCHAR* Tips[] = { TEXT("Pull the hand brake in a bend to start a drift, then hold it with the gas"), TEXT("Press M for the map: click anywhere to drive there or to be there at once"), TEXT("Press Tab for the driver's seat"), TEXT("R puts your car back on the road"), TEXT("Hit a car hard enough and it burns. Keep your distance"), TEXT("Trees and lamps give way to your car. They are back when you are gone"), TEXT("N changes the weather, B lets the day run"), TEXT("The weather can be the real one in Yerevan right now: Settings, Weather") };
	FString Ui(const FString& N) { return FPaths::ProjectContentDir() / TEXT("UI") / N; }
}

FString FYerevanLoading::Picture() { TArray<FString> L; IFileManager::Get().FindFiles(L, *Ui(TEXT("Loading_*.jpg")), true, false); L.Sort(); return L.Num() ? Ui(L[Which % L.Num()]) : FString(); }
float FYerevanLoading::Age() { return Shown > 0 ? float(FPlatformTime::Seconds() - Shown) : 0; }
FString FYerevanLoading::Tip() { return Tips[(Which + int32(Age() / 7)) % UE_ARRAY_COUNT(Tips)]; }
float FYerevanLoading::Done()
{
	if (Began <= 0) return 1; const float T = float(FPlatformTime::Seconds() - Began) / Usual; return T < .8f ? T : .8f + .19f * (1 - FMath::Exp((.8f - T) / .2f));  // slower than usual: it slows down instead of standing at its end
}
void FYerevanLoading::Finished()
{
	if (Began <= 0) return;
	GConfig->SetFloat(Section, TEXT("LoadTime"), FMath::Clamp(float(FPlatformTime::Seconds() - Began), 3.f, 300.f), GGameUserSettingsIni); GConfig->SetInt(Section, TEXT("Starts"), Which + 1, GGameUserSettingsIni); Began = 0;
}

/** Drawn on Slate's own loading thread: no UObjects in here. */
class SYerevanLoading : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SYerevanLoading) {} SLATE_END_ARGS()
	void Construct(const FArguments&)
	{
		SetCanTick(false); Picture = Load(FYerevanLoading::Picture(), TEXT("YerevanLoading")); Logo = Load(Ui(TEXT("Logo.png")), TEXT("YerevanLogo")); Fill = Load(Ui(TEXT("LogoFill.png")), TEXT("YerevanLogoFill"));
		auto Font = [](const TCHAR* N) { return MakeShared<FStandaloneCompositeFont>(NAME_None, Ui(N), EFontHinting::Default, EFontLoadingPolicy::LazyLoad); }; Black = Font(TEXT("Yerevan-Black.ttf")); Regular = Font(TEXT("Yerevan-Medium.ttf"));
	}
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1920, 1080); }
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
	{
		using L_ = FYerevanLoading; const FVector2f S = FVector2f(G.GetLocalSize()); auto Box = [&](int32 Up, float X, float Y, float W, float H, const FSlateBrush* B, const FLinearColor& C) { FSlateDrawElement::MakeBox(Out, Layer + Up, G.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Y))), B, ESlateDrawEffect::None, C); };
		const float K = L_::Scale(S.X, S.Y), L = L_::Margin(S.X / K) * K, R = S.X - L, In = FMath::Clamp(L_::Age() / .6f, 0.f, 1.f), Done = L_::Done(); Box(0, 0, 0, S.X, S.Y, &Plain, FLinearColor::Black);
		if (Picture) { const FVector2f P(Picture->GetImageSize()); const FVector2f F = P * FMath::Max(S.X / P.X, S.Y / P.Y) * L_::Zoom(); Box(1, (S.X - F.X) / 2, (S.Y - F.Y) / 2, F.X, F.Y, Picture.Get(), FLinearColor(1, 1, 1, In)); }
		const float W = L_::LogoW * K, H = W * L_::LogoRatio, Y = S.Y - L_::LogoUp * K;
		if (Logo) Box(2, L, Y, W, H, Logo.Get(), FLinearColor::White);
		if (Fill) { const float U = L_::FillX * Done; Fill->SetUVRegion(FBox2f(FVector2f(0, 0), FVector2f(U, 1))); Box(3, L, Y, W * U, H, Fill.Get(), FLinearColor::White); }
		auto Text = [&](const FString& T, float X, float Mid, const TSharedPtr<const FCompositeFont>& F, float Size, float A, bool bRight) { const FSlateFontInfo I(F, Size * K * .75f); const FVector2f M(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(T, I)); FSlateDrawElement::MakeText(Out, Layer + 4, G.ToPaintGeometry(M, FSlateLayoutTransform(FVector2f(bRight ? X - M.X : X, Mid - M.Y / 2))), T, I, ESlateDrawEffect::None, FLinearColor(1, 1, 1, A * In)); };
		Text(FString::FromInt(FMath::Min(99, FMath::FloorToInt(Done * 100))), R, Y + H - 58 * K, Black, 150, 1, true); Text(L_::Tip(), L, S.Y - (L_::LineUp + 44) * K, Regular, 23, .8f, false); Text(TEXT("40.1776\u00B0 N   44.5126\u00B0 E"), R, 70 * K, Regular, 18, .7f, true); Text(TEXT("Republic Square, Yerevan"), L, 70 * K, Regular, 18, .7f, false);
		Box(4, L, S.Y - L_::LineUp * K, R - L, L_::LineH * K, &Plain, FLinearColor(1, 1, 1, .2f)); Box(5, L, S.Y - L_::LineUp * K, (R - L) * Done, L_::LineH * K, &Plain, FLinearColor(1, 1, 1, 1)); return Layer + 5;
	}
private:
	static TSharedPtr<FSlateDynamicImageBrush> Load(const FString& F, const TCHAR* N)
	{
		FImage I; if (F.IsEmpty() || !FImageUtils::LoadImage(*F, I)) return nullptr; I.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB); return FSlateDynamicImageBrush::CreateWithImageData(N, FVector2D(I.SizeX, I.SizeY), TArray<uint8>(I.RawData.GetData(), I.RawData.Num()));
	}
	TSharedPtr<FSlateDynamicImageBrush> Picture, Logo, Fill; TSharedPtr<const FCompositeFont> Black, Regular; FSlateColorBrush Plain = FSlateColorBrush(FLinearColor::White);
};

class FYerevanLoadingModule : public IModuleInterface
{
	virtual void StartupModule() override
	{
		if (!IsMoviePlayerEnabled() || !FSlateApplication::IsInitialized()) return;
		Began = Shown = FPlatformTime::Seconds(); GConfig->GetFloat(Section, TEXT("LoadTime"), Usual, GGameUserSettingsIni); Usual = FMath::Clamp(Usual, 3.f, 300.f); GConfig->GetInt(Section, TEXT("Starts"), Which, GGameUserSettingsIni); Which = FMath::Max(0, Which);
		FLoadingScreenAttributes A; A.bAutoCompleteWhenLoadingCompletes = true; A.WidgetLoadingScreen = SNew(SYerevanLoading); GetMoviePlayer()->SetupLoadingScreen(A);
	}
};
IMPLEMENT_MODULE(FYerevanLoadingModule, YerevanLoading)
