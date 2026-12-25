#pragma once
/** This car runs on the tyres of DriftCar.h. bEasy: it slides only after the hand brake; false: the gas alone is enough. Call it every frame after physics; a new or rebuilt car is noticed. */
void FitTyres(class APawn* Car, bool bEasy);
