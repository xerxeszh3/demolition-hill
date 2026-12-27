// SPDX-License-Identifier: GPL-3.0-or-later
// -menutest: goes through the menus by keyboard, looks at what comes of it
// and takes pictures. -menutest=host and -menutest=guest, started together, do
// that to each other: finding a game, joining, leaving in the middle of a
// round, coming back, the lobby after a round and the host going away.
// -menutest=career does only the career part of the first.
// -menutest=people takes a picture of every driver.
#include "DHGameMode.h"

#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#include "DHBodywork.h"
#include "DHCar.h"
#include "DHArcade.h"
#include "DHControls.h"
#include "DHMenu.h"
#include "DHNet.h"
#include "DHPicture.h"
#include "DHSettings.h"
#include "DHSound.h"
#include "DemolitionHill.h"

namespace
{
	// wait: seconds; key: pressed for a frame; hold and let: for longer; shot: a picture; is: must be so;
	// click: a row, and how far along it, by mouse;
	// hover: the mouse over all rows, one after the other, and to this one; none of them may move;
	// until: like is, once it is so; mark: remembers where the truck is, for moved.
	// A career: a car, a repair, an event left early, another one, and all over again.
#define DH_CAREER_STEPS \
		TEXT("until page DEMO HILL"), TEXT("is row 0"), TEXT("key Down"), TEXT("is row 1"), TEXT("key Enter"), TEXT("is page CAREER"), TEXT("is row 0"), TEXT("is money 1200"), TEXT("is owned 0"), TEXT("is played 0"), TEXT("wait 1.5"), TEXT("shot 34-career"), \
		TEXT("key Enter"), TEXT("is page EVENTS"), TEXT("is events 5"), TEXT("wait 0.3"), TEXT("shot 35-events"), TEXT("key Enter"), TEXT("is page EVENTS"), TEXT("is menu 1"), TEXT("is events 5"), TEXT("wait 0.3"), TEXT("shot 36-no-car"), TEXT("key Escape"), TEXT("is page CAREER"), TEXT("is row 0"), \
		TEXT("key Down"), TEXT("key Enter"), TEXT("is page GARAGE"), TEXT("wait 0.3"), TEXT("shot 37-empty"), TEXT("key Enter"), TEXT("is page FOR SALE"), TEXT("is offers 5"), TEXT("wait 1.5"), TEXT("shot 38-lot"), TEXT("key Down"), TEXT("key Down"), TEXT("wait 1.5"), TEXT("shot 39-lot"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 4"), TEXT("key Enter"), TEXT("is page FOR SALE"), TEXT("is owned 0"), TEXT("wait 1.5"), TEXT("shot 40-too-dear"), \
		TEXT("key Escape"), TEXT("is page CAREER"), TEXT("is row 2"), TEXT("key Enter"), TEXT("is row 0"), TEXT("key Enter"), TEXT("is page GARAGE"), TEXT("is owned 1"), TEXT("is offers 4"), TEXT("wait 1.5"), TEXT("shot 41-mine"), TEXT("key Down"), TEXT("key Right"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 4"), TEXT("key Enter"), TEXT("is page GARAGE"), TEXT("is row 4"), TEXT("wait 1.5"), TEXT("shot 42-body"), TEXT("key Enter"), TEXT("is row 4"), TEXT("wait 0.3"), TEXT("shot 43-again"), \
		TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 7"), TEXT("key Enter"), TEXT("is page TYRES"), TEXT("is row 0"), TEXT("is best 0"), TEXT("key Down"), TEXT("key Down"), TEXT("wait 0.3"), TEXT("shot 43-tyres"), TEXT("key Enter"), TEXT("is page TYRES"), TEXT("is row 2"), TEXT("is best 2"), TEXT("key Up"), TEXT("key Enter"), TEXT("key Up"), TEXT("key Enter"), TEXT("is row 0"), TEXT("is best 0"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is best 2"), TEXT("wait 3"), TEXT("shot 43-mud"), TEXT("key Escape"), TEXT("is page GARAGE"), TEXT("is row 7"), TEXT("key Down"), TEXT("is row 8"), TEXT("key Enter"), TEXT("is owned 1"), TEXT("is row 8"), TEXT("wait 0.3"), TEXT("shot 44-sure"), TEXT("key Up"), TEXT("key Escape"), TEXT("is page CAREER"), TEXT("is row 1"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 3"), TEXT("key Enter"), TEXT("is owned 1"), TEXT("wait 0.3"), TEXT("shot 45-over"), TEXT("key Up"), TEXT("key Down"), TEXT("key Enter"), TEXT("is owned 1"), TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("is row 1"), \
		TEXT("key Enter"), TEXT("is page CAREER"), TEXT("key Enter"), TEXT("is page EVENTS"), TEXT("wait 0.3"), TEXT("shot 45-advice"), TEXT("key Down"), TEXT("is row 1"), TEXT("wait 0.3"), TEXT("shot 45-other"), TEXT("key Enter"), TEXT("wait 8"), TEXT("until held 0"), TEXT("is menu 0"), TEXT("is career 1"), TEXT("is cars 4"), TEXT("is mine 1"), TEXT("is fitted 2"), TEXT("is places 4"), TEXT("is settled 0"), TEXT("wait 1"), TEXT("shot 46-event"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page PAUSED"), TEXT("wait 0.3"), TEXT("shot 47-paused"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page SETTINGS"), TEXT("key Escape"), TEXT("is page PAUSED"), TEXT("is row 1"), TEXT("key Down"), TEXT("is row 2"), TEXT("key Enter"), \
		TEXT("wait 1"), TEXT("until menu 1"), TEXT("until page CAREER"), TEXT("is career 0"), TEXT("is played 1"), TEXT("is owned 1"), TEXT("is events 5"), TEXT("is offers 5"), TEXT("wait 3"), TEXT("shot 48-back"), TEXT("careerfile"), TEXT("is played 1"), TEXT("is owned 1"), \
		TEXT("key Enter"), TEXT("is page EVENTS"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 3"), TEXT("key Enter"), TEXT("wait 8"), TEXT("until held 0"), TEXT("is career 1"), TEXT("is running 4"), TEXT("key Enter"), TEXT("wait 0.4"), TEXT("is career 1"), TEXT("is held 0"), TEXT("shot 49-leave"), TEXT("key Enter"), TEXT("wait 1"), TEXT("until menu 1"), TEXT("until page CAREER"), TEXT("is played 2"), \
		TEXT("key Down"), TEXT("key Enter"), TEXT("is page GARAGE"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 8"), TEXT("key Enter"), TEXT("key Enter"), TEXT("is page GARAGE"), TEXT("is owned 0"), TEXT("wait 1.5"), TEXT("shot 50-sold"), TEXT("key Escape"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 3"), TEXT("key Enter"), TEXT("key Enter"), TEXT("is page CAREER"), TEXT("is money 1200"), TEXT("is best 0"), TEXT("is played 0"), TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("is row 1"), TEXT("wait 1"), TEXT("shot 51-main")

	const TCHAR* const Script[] = {
		TEXT("wait 7"), TEXT("is page DEMO HILL"), TEXT("is row 0"), TEXT("is menu 1"), TEXT("shot 01-main"), TEXT("hover 5"), TEXT("is row 5"), TEXT("hover 0"), TEXT("is row 0"),
		TEXT("click 3 0.96"), TEXT("is row 3"), TEXT("is car 1"), TEXT("click 3 0.5"), TEXT("is car 0"), TEXT("click 14 0.1"), TEXT("is page SETTINGS"),
		TEXT("click 4 0.656"), TEXT("is row 4"), TEXT("is crowd 50"), TEXT("click 4 0.05"), TEXT("is crowd 50"), TEXT("click 9 0.1"), TEXT("is page DEMO HILL"), TEXT("is row 14"),
		TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 0"),
		TEXT("key Up"), TEXT("is row 16"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 1"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 3"),
		TEXT("key Right"), TEXT("key Right"), TEXT("is car 2"), TEXT("wait 1.5"), TEXT("shot 02-wagon"),
		TEXT("key Down"), TEXT("key Left"), TEXT("is paint 10"), TEXT("key Right"), TEXT("key Right"), TEXT("key Right"), TEXT("is paint 2"), TEXT("wait 1"), TEXT("shot 03-paint"),
		TEXT("key Down"), TEXT("is row 5"), TEXT("is driver 1"), TEXT("wait 2.5"), TEXT("shot 03-driver"), TEXT("key Right"), TEXT("is driver 2"), TEXT("wait 1"), TEXT("shot 03-another"), TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("is driver 10"), TEXT("key Right"), TEXT("key Right"), TEXT("is driver 1"), TEXT("key Down"), TEXT("is row 6"), TEXT("is manual 0"), TEXT("key Right"), TEXT("is manual 1"), TEXT("wait 0.3"), TEXT("shot 03-manual"), TEXT("key Left"), TEXT("is manual 0"), TEXT("key Down"), TEXT("is row 7"), TEXT("is tyres 0"), TEXT("key Right"), TEXT("is tyres 1"), TEXT("wait 3"), TEXT("shot 03-dirt"), TEXT("key Right"), TEXT("wait 0.5"), TEXT("shot 03-mud"), TEXT("key Right"), TEXT("wait 0.5"), TEXT("shot 03-slicks"), TEXT("key Right"), TEXT("wait 0.5"), TEXT("shot 03-rain"), TEXT("key Right"), TEXT("is tyres 5"), TEXT("wait 0.5"), TEXT("shot 03-snow"), TEXT("key Right"), TEXT("is tyres 0"), TEXT("key Left"), TEXT("is tyres 5"), TEXT("key Down"), TEXT("key Right"), TEXT("wait 8"), TEXT("is paving 1"), TEXT("is row 8"), TEXT("is car 2"), TEXT("shot 04-asphalt"),
		TEXT("key Down"), TEXT("key Right"), TEXT("wait 8"), TEXT("is time 1"), TEXT("is row 9"), TEXT("shot 05-day"),
		TEXT("key Up"), TEXT("key Right"), TEXT("wait 0.2"), TEXT("key Down"), TEXT("key Left"), TEXT("wait 8"), TEXT("is paving 2"), TEXT("is time 0"), TEXT("shot 06-snow"),
		TEXT("key Down"), TEXT("key Right"), TEXT("wait 8"), TEXT("is weather 1"), TEXT("is row 10"), TEXT("shot 06-heavy"), TEXT("key Right"), TEXT("is weather 2"), TEXT("key Right"), TEXT("wait 8"), TEXT("is weather 0"),
		TEXT("key Down"), TEXT("key Right"), TEXT("is game 1"), TEXT("is row 11"), TEXT("wait 0.3"),
		TEXT("key Down"), TEXT("is row 12"), TEXT("key Right"), TEXT("is laps 10"), TEXT("key Left"), TEXT("key Left"), TEXT("is laps 3"), TEXT("shot 06-laps"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 7"), TEXT("wait 3"), TEXT("shot 06-longest"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 12"), TEXT("click 12 0.96"), TEXT("is laps 5"),
		TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page SETTINGS"), TEXT("key Escape"), TEXT("is row 15"), TEXT("click 11 0.96"), TEXT("is game 2"), TEXT("is row 11"), TEXT("shot 06-eight"), TEXT("click 11 0.96"), TEXT("is game 3"), TEXT("is row 11"), TEXT("wait 0.3"), TEXT("shot 06-derby"), TEXT("click 11 0.96"), TEXT("is game 4"), TEXT("is row 11"), TEXT("wait 0.3"), TEXT("shot 06-road"), TEXT("click 11 0.96"), TEXT("is game 5"), TEXT("is row 11"), TEXT("is circuit 0"), TEXT("is laps 3"), TEXT("wait 0.3"), TEXT("shot 06-arcade"), TEXT("key Down"), TEXT("is row 12"), TEXT("key Right"), TEXT("wait 1"), TEXT("is circuit 1"), TEXT("is laps 11"), TEXT("shot 06-circuit"), TEXT("key Right"), TEXT("key Right"), TEXT("is circuit 3"), TEXT("key Right"), TEXT("is circuit 0"), TEXT("is laps 3"), TEXT("key Down"), TEXT("key Left"), TEXT("is laps 2"), TEXT("key Up"), TEXT("key Right"), TEXT("key Left"), TEXT("is laps 3"), TEXT("click 11 0.96"), TEXT("is game 0"), TEXT("is row 11"),
		TEXT("key Down"), TEXT("key Left"), TEXT("is bots 6"),
		TEXT("key Down"), TEXT("is rough 1"), TEXT("key Right"), TEXT("is rough 2"), TEXT("wait 0.3"), TEXT("shot 06-mean"), TEXT("key Right"), TEXT("is rough 0"), TEXT("key Right"), TEXT("is rough 1"), TEXT("is row 13"),
		TEXT("key Down"), TEXT("key Enter"), TEXT("is page SETTINGS"), TEXT("key Left"), TEXT("is volume 75"), TEXT("wait 0.5"), TEXT("shot 07-settings"),
		TEXT("key Up"), TEXT("is row 9"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 5"), TEXT("key Left"), TEXT("is rumble 95"), TEXT("key Down"), TEXT("is row 6"), TEXT("is inside 0"), TEXT("key Right"), TEXT("is inside 1"), TEXT("wait 0.3"), TEXT("shot 07-view"), TEXT("key Right"), TEXT("is inside 0"), TEXT("key Down"), TEXT("is row 7"), TEXT("key Enter"), TEXT("is page GRAPHICS"), TEXT("is row 0"), TEXT("is quality 3"), TEXT("wait 0.3"), TEXT("shot 07-graphics"),
		TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("is quality 0"), TEXT("wait 4"), TEXT("shot 08-low"),
		TEXT("key Right"), TEXT("wait 3"), TEXT("shot 09-medium"), TEXT("key Right"), TEXT("wait 3"), TEXT("shot 10-high"), TEXT("key Right"), TEXT("is quality 3"),
		// The upscalers, from the plain to the finest; it takes a card that can do FSR 3 at least.
		TEXT("key Down"), TEXT("is row 1"), TEXT("is upscaler 0"), TEXT("is fsr 0"), TEXT("key Right"), TEXT("is upscaler 1"), TEXT("wait 3"), TEXT("is fsr 1"), TEXT("is trouble 0"), TEXT("shot 10-fsr"), TEXT("key Down"), TEXT("key Right"), TEXT("is resolution 33"), TEXT("wait 2"), TEXT("shot 10-fsr33"), TEXT("key Right"), TEXT("is resolution 50"), TEXT("wait 1"), TEXT("key Right"), TEXT("is resolution 59"), TEXT("wait 1"), TEXT("key Right"), TEXT("is resolution 67"), TEXT("wait 2"), TEXT("shot 10-fsr67"), TEXT("is trouble 0"), TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("is resolution 0"),
		TEXT("key Up"), TEXT("key Right"), TEXT("is upscaler 2"), TEXT("wait 2"), TEXT("shot 10-taa"), TEXT("key Right"), TEXT("is upscaler 0"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 3"), TEXT("key Right"), TEXT("is sharpness 5"), TEXT("key Left"), TEXT("is sharpness 0"), TEXT("key Down"), TEXT("is row 4"), TEXT("wait 0.3"), TEXT("shot 10-delay"), TEXT("key Right"), TEXT("is lessdelay 1"), TEXT("wait 1"), TEXT("key Left"), TEXT("is lessdelay 0"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 8"), TEXT("key Right"), TEXT("is count 1"), TEXT("key Right"), TEXT("is count 0"),
		TEXT("key Down"), TEXT("is row 9"), TEXT("key Enter"), TEXT("is page ADVANCED"), TEXT("is row 0"), TEXT("is rays 1"), TEXT("wait 0.3"), TEXT("shot 10-advanced"), TEXT("key Right"), TEXT("is rays 0"), TEXT("wait 3"), TEXT("shot 10-norays"), TEXT("key Right"), TEXT("is rays 1"), TEXT("key Down"), TEXT("is blur 1"), TEXT("key Right"), TEXT("is blur 0"), TEXT("key Right"), TEXT("is blur 1"), TEXT("key Down"), TEXT("is row 2"), TEXT("key Left"), TEXT("is light 2"), TEXT("is quality -1"), TEXT("wait 0.3"), TEXT("key Escape"), TEXT("is page GRAPHICS"), TEXT("is row 9"), TEXT("shot 10-mixed"), TEXT("key Enter"), TEXT("key Down"), TEXT("key Down"), TEXT("key Right"), TEXT("is light 3"), TEXT("is quality 3"), TEXT("key Escape"), TEXT("key Escape"), TEXT("is page SETTINGS"), TEXT("is row 7"),
		TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("is row 14"),
		TEXT("key Down"), TEXT("key Enter"), TEXT("is page CREDITS"), TEXT("wait 1"), TEXT("shot 11-credits"), TEXT("key PageDown"), TEXT("key PageDown"), TEXT("wait 0.5"), TEXT("shot 12-credits"),
		TEXT("key Gamepad_FaceButton_Right"), TEXT("is page DEMO HILL"), TEXT("is row 15"),
		TEXT("key Gamepad_DPad_Down"), TEXT("key Gamepad_DPad_Down"), TEXT("is row 0"), TEXT("key Gamepad_FaceButton_Bottom"),
		TEXT("wait 10"), TEXT("is menu 0"), TEXT("is paused 0"), TEXT("is page -"), TEXT("is cars 7"), TEXT("is fitted 5"), TEXT("shot 13-playing"),
		// the driver's seat, over the shoulder, and the horn, by the keys and on a gamepad
		TEXT("is inside 0"), TEXT("is seat 0"), TEXT("key V"), TEXT("wait 0.5"), TEXT("is inside 1"), TEXT("is seat 1"), TEXT("shot 13-inside"), TEXT("hold C"), TEXT("wait 0.3"), TEXT("shot 13-inside-back"), TEXT("let C"), TEXT("hold H"), TEXT("wait 0.3"), TEXT("is horn 1"), TEXT("let H"), TEXT("wait 0.3"), TEXT("is horn 0"), TEXT("key Gamepad_RightThumbstick"), TEXT("wait 0.5"), TEXT("is seat 0"), TEXT("hold Gamepad_LeftThumbstick"), TEXT("wait 0.3"), TEXT("shot 13-back"), TEXT("let Gamepad_LeftThumbstick"), TEXT("hold Gamepad_FaceButton_Left"), TEXT("wait 0.3"), TEXT("is horn 1"), TEXT("let Gamepad_FaceButton_Left"), TEXT("wait 0.3"), TEXT("is horn 0"),
		TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page PAUSED"), TEXT("is paused 1"), TEXT("mark"), TEXT("wait 3"), TEXT("is moved 0"), TEXT("shot 14-paused"),
		TEXT("key Escape"), TEXT("is page -"), TEXT("is paused 0"), TEXT("wait 0.05"), TEXT("is jumped 0"), TEXT("wait 2"), TEXT("is moved 1"),
		TEXT("key Gamepad_Special_Right"), TEXT("wait 0.3"), TEXT("is paused 1"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 1"), TEXT("is paused 0"), TEXT("is held 1"),
		TEXT("wait 4"), TEXT("is held 0"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page SETTINGS"), TEXT("key Escape"), TEXT("is page PAUSED"), TEXT("is row 2"),
		TEXT("key Down"), TEXT("key Enter"), TEXT("wait 8"), TEXT("is menu 1"), TEXT("is page DEMO HILL"), TEXT("is car 2"), TEXT("is volume 75"), TEXT("is paused 0"), TEXT("shot 15-back"),
		// a race on the figure eight: started, started over by two presses of Enter, and left
		TEXT("is row 0"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 11"), TEXT("key Right"), TEXT("key Right"), TEXT("is game 2"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 0"), TEXT("key Enter"),
		TEXT("wait 10"), TEXT("is menu 0"), TEXT("is held 0"), TEXT("is cars 7"), TEXT("is places 7"), TEXT("shot 16-race"),
		TEXT("key Enter"), TEXT("wait 0.4"), TEXT("is held 0"), TEXT("shot 17-again"), TEXT("key Enter"), TEXT("wait 0.5"), TEXT("is held 1"),
		TEXT("wait 4"), TEXT("is held 0"), TEXT("key Gamepad_Special_Left"), TEXT("wait 0.3"), TEXT("is page PAUSED"), TEXT("shot 18-paused"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"),
		TEXT("wait 8"), TEXT("is menu 1"), TEXT("is game 2"),
		// hosting, with nobody else there
		TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("is row 0"), TEXT("hover 1"), TEXT("is row 1"), TEXT("hover 0"), TEXT("is row 0"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("key BackSpace"),
		TEXT("type Wes D"), TEXT("is name Wes D"), TEXT("is row 0"), TEXT("key Down"), TEXT("key Down"), TEXT("type 12./34"), TEXT("is address 12.34"), TEXT("shot 19-together"),
		TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("is online 0"), TEXT("wait 0.3"), TEXT("shot 20-no-address"), TEXT("type .1.1"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page LOBBY"), TEXT("is online 1"), TEXT("wait 0.3"), TEXT("shot 21-joining"),
		TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("is online 0"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page LOBBY"), TEXT("wait 0.5"), TEXT("is people 1"), TEXT("shot 22-lobby"),
		TEXT("key Down"), TEXT("key Right"), TEXT("is car 3"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 5"), TEXT("is tyres 5"), TEXT("key Left"), TEXT("is tyres 4"), TEXT("key Down"), TEXT("key Right"), TEXT("wait 8"), TEXT("is page LOBBY"), TEXT("is people 1"), TEXT("is paving 0"), TEXT("is row 6"),
		TEXT("key Escape"), TEXT("is page LOBBY"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 0"), TEXT("key Enter"),
		TEXT("wait 12"), TEXT("is menu 0"), TEXT("is cars 7"), TEXT("is fitted 4"), TEXT("is held 0"), TEXT("shot 23-hosting"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page MENU"), TEXT("is paused 0"), TEXT("shot 24-menu"),
		TEXT("key Escape"), TEXT("is page -"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 0.5"), TEXT("is page -"), TEXT("is held 1"), TEXT("wait 4"), TEXT("is held 0"),
		TEXT("key Escape"), TEXT("wait 0.3"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 8"), TEXT("is menu 1"), TEXT("is page LOBBY"), TEXT("is people 1"), TEXT("is row 0"),
		TEXT("key Up"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("is online 0"), TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("is row 2"),
		// a derby: started, started over and left
		TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 11"), TEXT("key Right"), TEXT("is game 3"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 0"), TEXT("key Enter"),
		TEXT("wait 8"), TEXT("until held 0"), TEXT("wait 1"), TEXT("is menu 0"), TEXT("is cars 7"), TEXT("is running 7"), TEXT("is timed 1"), TEXT("wait 3"), TEXT("shot 25-derby"),
		TEXT("key Enter"), TEXT("wait 0.4"), TEXT("is held 0"), TEXT("key Enter"), TEXT("wait 0.5"), TEXT("is held 1"), TEXT("is timed 0"), TEXT("wait 4"), TEXT("is held 0"), TEXT("is timed 1"),
		TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page PAUSED"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 8"), TEXT("is menu 1"), TEXT("is game 3"),
		// an arcade race: something found, and used with the key and on a gamepad
		TEXT("until page DEMO HILL"), TEXT("is row 0"), TEXT("click 11 0.96"), TEXT("click 11 0.96"), TEXT("is game 5"), TEXT("is row 11"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 0"), TEXT("key Enter"), TEXT("wait 8"), TEXT("until held 0"), TEXT("is menu 0"), TEXT("is cars 7"), TEXT("is places 7"), TEXT("is has 0"), TEXT("key F"), TEXT("is has 0"), TEXT("give 2"), TEXT("wait 0.4"), TEXT("shot 25-opening"), TEXT("wait 1.4"), TEXT("is has 2"), TEXT("shot 25-found"), TEXT("key F"), TEXT("wait 0.3"), TEXT("is has 0"), TEXT("give 4"), TEXT("wait 1.8"), TEXT("is uses 3"), TEXT("key Gamepad_FaceButton_Right"), TEXT("wait 0.3"), TEXT("is uses 2"), TEXT("is page -"),
		TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page PAUSED"), TEXT("shot 25-paused"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 8"), TEXT("is menu 1"), TEXT("until page DEMO HILL"), TEXT("is game 5"), TEXT("click 11 0.96"), TEXT("click 11 0.96"), TEXT("click 11 0.96"), TEXT("click 11 0.96"), TEXT("is game 3"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 0"),
		// keys of the player's own, and the manual driven with them
		TEXT("until page DEMO HILL"), TEXT("is row 0"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 14"), TEXT("key Enter"), TEXT("is page SETTINGS"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 8"), TEXT("key Enter"), TEXT("is page CONTROLS"), TEXT("is row 0"), TEXT("wait 0.3"), TEXT("shot 26-controls"),
		TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 6"), TEXT("is up E"), TEXT("key Enter"), TEXT("is listening 1"), TEXT("wait 0.3"), TEXT("shot 27-listening"), TEXT("key P"), TEXT("is listening 0"), TEXT("is row 6"), TEXT("is up P"), TEXT("is down Q"),
		TEXT("key Enter"), TEXT("key Escape"), TEXT("is listening 0"), TEXT("is page CONTROLS"), TEXT("is up P"), TEXT("key Enter"), TEXT("key Enter"), TEXT("is listening 0"), TEXT("is up P"), TEXT("wait 0.3"), TEXT("shot 28-taken"), TEXT("key Enter"), TEXT("key Q"), TEXT("is up Q"), TEXT("is down P"),
		TEXT("key Enter"), TEXT("key W"), TEXT("is up W"), TEXT("is throttle Up"), TEXT("key Enter"), TEXT("key Gamepad_FaceButton_Left"), TEXT("is uppad X"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is listening 1"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is uppad A"), TEXT("is handpad X"), TEXT("is hornpad RB"), TEXT("wait 0.3"), TEXT("shot 29-swapped"),
		TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 14"), TEXT("key Enter"), TEXT("is up E"), TEXT("is down Q"), TEXT("is throttle W or Up"), TEXT("is uppad RB"), TEXT("is handpad A"), TEXT("click 6 0.9"), TEXT("is listening 1"), TEXT("key P"), TEXT("is up P"), TEXT("click 0 0.96"), TEXT("is manual 1"), TEXT("reload"), TEXT("is up P"), TEXT("is down Q"), TEXT("is throttle W or Up"), TEXT("is uppad RB"), TEXT("is manual 1"),
		TEXT("key Escape"), TEXT("is page SETTINGS"), TEXT("is row 8"), TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("is row 14"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 0"), TEXT("key Enter"),
		TEXT("wait 8"), TEXT("until held 0"), TEXT("is menu 0"), TEXT("wait 0.5"), TEXT("is gear 1"), TEXT("shot 30-manual"), TEXT("key P"), TEXT("wait 0.3"), TEXT("is gear 2"), TEXT("key E"), TEXT("wait 0.3"), TEXT("is gear 2"), TEXT("key Q"), TEXT("wait 0.3"), TEXT("is gear 1"), TEXT("key Q"), TEXT("wait 0.3"), TEXT("is gear 0"), TEXT("key Q"), TEXT("wait 0.3"), TEXT("is gear -1"), TEXT("key Q"), TEXT("wait 0.3"), TEXT("is gear -1"), TEXT("shot 31-reverse"),
		TEXT("key Gamepad_RightShoulder"), TEXT("wait 0.3"), TEXT("is gear 0"), TEXT("key Gamepad_RightShoulder"), TEXT("wait 0.3"), TEXT("is gear 1"), TEXT("key G"), TEXT("wait 0.3"), TEXT("is manual 0"), TEXT("shot 32-automatic"), TEXT("key Gamepad_DPad_Up"), TEXT("wait 0.3"), TEXT("is manual 1"), TEXT("shot 33-gamepad"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page PAUSED"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 8"), TEXT("is menu 1"), TEXT("is manual 1"), TEXT("is up P"),
		DH_CAREER_STEPS
	};
	const TCHAR* const CareerScript[] = {
		TEXT("wait 7"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Right"), TEXT("key Right"), TEXT("is car 2"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"),
		DH_CAREER_STEPS
	};
	const TCHAR* const HostScript[] = {
		TEXT("wait 7"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page LOBBY"), TEXT("until people 2"), TEXT("wait 1"), TEXT("is row 0"), TEXT("shot 1-lobby"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 9"), TEXT("key Left"), TEXT("is game 5"), TEXT("wait 5"), TEXT("shot 1-arcade"), TEXT("key Right"), TEXT("is game 0"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 0"), TEXT("key Enter"),
		TEXT("wait 1"), TEXT("until menu 0"), TEXT("until held 0"), TEXT("is cars 9"),
		// the guest leaves, and comes back while we play
		TEXT("until people 1"), TEXT("wait 1"), TEXT("is menu 0"), TEXT("is cars 9"), TEXT("until people 2"), TEXT("wait 4"), TEXT("is menu 0"),
		TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page MENU"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 1"), TEXT("until held 1"), TEXT("until held 0"), TEXT("is cars 9"), TEXT("wait 4"), TEXT("shot 2-together"),
		TEXT("key Escape"), TEXT("wait 0.3"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 1"), TEXT("until menu 1"), TEXT("until page LOBBY"), TEXT("is people 2"), TEXT("wait 7"), TEXT("is people 2"),
		TEXT("key Up"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("is online 0"),
	};
	const TCHAR* const GuestScript[] = {
		TEXT("wait 7"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("until found 1"), TEXT("wait 0.3"), TEXT("is row 0"), TEXT("key Up"), TEXT("is row 5"), TEXT("key Up"), TEXT("is row 4"), TEXT("shot 1-found"), TEXT("key Enter"), TEXT("is page LOBBY"), TEXT("until in 1"), TEXT("wait 0.5"), TEXT("is playing 0"), TEXT("shot 2-lobby"), TEXT("wait 4.5"), TEXT("shot 2-arcade"),
		TEXT("until menu 0"), TEXT("wait 1"), TEXT("until held 0"), TEXT("is cars 9"), TEXT("wait 4"), TEXT("shot 3-playing"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page MENU"), TEXT("is paused 0"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"),
		TEXT("wait 1"), TEXT("until menu 1"), TEXT("until page DEMO HILL"), TEXT("wait 3"), TEXT("is online 0"),
		TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("until found 1"), TEXT("wait 0.3"), TEXT("key Up"), TEXT("key Up"), TEXT("key Enter"), TEXT("until in 1"), TEXT("wait 0.5"), TEXT("is playing 1"), TEXT("is menu 1"), TEXT("shot 4-waiting"),
		TEXT("until menu 0"), TEXT("wait 1"), TEXT("until held 0"), TEXT("is cars 9"), TEXT("wait 2"), TEXT("shot 5-again"),
		TEXT("until menu 1"), TEXT("until page LOBBY"), TEXT("is in 1"), TEXT("wait 1"), TEXT("is playing 0"), TEXT("shot 6-back"),
		TEXT("until online 0"), TEXT("wait 0.5"), TEXT("is page TOGETHER"), TEXT("shot 7-host-left"),
	};
	// Codes: no such thing, nobody there, given up, and one of our own. Needs the internet, and -code=.
	const TCHAR* const CodeScript[] = {
		TEXT("wait 7"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 2"), TEXT("type bcdfg-2345"), TEXT("is address BCDFG-2345"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("is online 0"), TEXT("wait 0.3"), TEXT("shot 1-no-code"),
		TEXT("type 7"), TEXT("key Enter"), TEXT("is page LOBBY"), TEXT("is online 1"), TEXT("wait 2"), TEXT("shot 2-looking"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("is online 0"), TEXT("wait 2"), TEXT("is page TOGETHER"),
		TEXT("key Down"), TEXT("key Down"), TEXT("is row 2"), TEXT("key Enter"), TEXT("is page LOBBY"), TEXT("until page TOGETHER"), TEXT("is online 0"), TEXT("is row 2"), TEXT("wait 0.3"), TEXT("shot 3-nobody"),
		TEXT("key Up"), TEXT("is row 1"), TEXT("key Enter"), TEXT("is page LOBBY"), TEXT("is people 1"), TEXT("until coded 1"), TEXT("wait 0.3"), TEXT("shot 4-lobby"), TEXT("key Down"), TEXT("is row 1"), TEXT("key Up"), TEXT("key Up"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("is online 0"), TEXT("wait 0.3"), TEXT("shot 5-left"),
	};
	// Without a keyboard. With -steamdeck.
	const TCHAR* const DeckScript[] = {
		TEXT("wait 7"), TEXT("is quality 0"), TEXT("shot 1-main"), TEXT("key Gamepad_DPad_Down"), TEXT("key Gamepad_DPad_Down"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is page TOGETHER"), TEXT("is row 0"), TEXT("is spelling 0"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is spelling 1"), TEXT("wait 0.3"), TEXT("shot 2-letters"),
		TEXT("key Gamepad_FaceButton_Left"), TEXT("key Gamepad_FaceButton_Left"), TEXT("is name Driv"), TEXT("key Gamepad_DPad_Down"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is name Drivq"), TEXT("key Gamepad_DPad_Up"), TEXT("key Gamepad_DPad_Up"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("key Gamepad_LeftStick_Down"), TEXT("key Gamepad_DPad_Down"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is name DrivqW"), TEXT("key Gamepad_FaceButton_Top"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is name DrivqW W"), TEXT("key Gamepad_FaceButton_Right"), TEXT("is spelling 0"), TEXT("is row 0"), TEXT("is page TOGETHER"),
		TEXT("key Gamepad_DPad_Down"), TEXT("key Gamepad_DPad_Down"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is spelling 1"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("key Gamepad_DPad_Right"), TEXT("key Gamepad_DPad_Right"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is address WR"), TEXT("wait 0.3"), TEXT("shot 3-code"), TEXT("key Gamepad_DPad_Up"), TEXT("key Gamepad_DPad_Up"), TEXT("key Gamepad_DPad_Right"), TEXT("key Gamepad_DPad_Right"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is spelling 0"), TEXT("is page TOGETHER"), TEXT("is row 2"), TEXT("key Gamepad_FaceButton_Right"), TEXT("is page DEMO HILL"),
		TEXT("key Gamepad_DPad_Up"), TEXT("key Gamepad_DPad_Up"), TEXT("key Gamepad_DPad_Up"), TEXT("wait 0.3"), TEXT("shot 4-low"),
	};
	// Everybody's portrait.
	const TCHAR* const PeopleScript[] = {
		TEXT("wait 7"), TEXT("is page DEMO HILL"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 5"), TEXT("wait 3"),
		TEXT("is driver 1"), TEXT("wait 1.2"), TEXT("shot 01"), TEXT("key Right"),
		TEXT("is driver 2"), TEXT("wait 1.2"), TEXT("shot 02"), TEXT("key Right"),
		TEXT("is driver 3"), TEXT("wait 1.2"), TEXT("shot 03"), TEXT("key Right"),
		TEXT("is driver 4"), TEXT("wait 1.2"), TEXT("shot 04"), TEXT("key Right"),
		TEXT("is driver 5"), TEXT("wait 1.2"), TEXT("shot 05"), TEXT("key Right"),
		TEXT("is driver 6"), TEXT("wait 1.2"), TEXT("shot 06"), TEXT("key Right"),
		TEXT("is driver 7"), TEXT("wait 1.2"), TEXT("shot 07"), TEXT("key Right"),
		TEXT("is driver 8"), TEXT("wait 1.2"), TEXT("shot 08"), TEXT("key Right"),
		TEXT("is driver 9"), TEXT("wait 1.2"), TEXT("shot 09"), TEXT("key Right"),
		TEXT("is driver 10"), TEXT("wait 1.2"), TEXT("shot 10"), TEXT("key Right"),
		TEXT("is driver 0"), TEXT("wait 1.2"), TEXT("shot 00"), TEXT("key Right"),
		TEXT("is driver 1"),
		// And the tallest hat in every car.
		TEXT("key Right"), TEXT("key Right"), TEXT("key Right"), TEXT("key Right"), TEXT("key Right"), TEXT("key Right"), TEXT("key Right"), TEXT("is driver 8"),
		TEXT("key Up"), TEXT("key Up"), TEXT("key Right"), TEXT("is car 1"), TEXT("key Down"), TEXT("key Down"), TEXT("wait 2.5"), TEXT("shot car1"),
		TEXT("key Up"), TEXT("key Up"), TEXT("key Right"), TEXT("is car 2"), TEXT("key Down"), TEXT("key Down"), TEXT("wait 2.5"), TEXT("shot car2"),
		TEXT("key Up"), TEXT("key Up"), TEXT("key Right"), TEXT("is car 3"), TEXT("key Down"), TEXT("key Down"), TEXT("wait 2.5"), TEXT("shot car3"),
		TEXT("key Up"), TEXT("key Up"), TEXT("key Right"), TEXT("is car 4"), TEXT("key Down"), TEXT("key Down"), TEXT("wait 2.5"), TEXT("shot car4"),
		TEXT("key Up"), TEXT("key Up"), TEXT("key Right"), TEXT("is car 5"), TEXT("key Down"), TEXT("key Down"), TEXT("wait 2.5"), TEXT("shot car5"),
		TEXT("key Up"), TEXT("key Up"), TEXT("key Right"), TEXT("is car 0"), TEXT("key Down"), TEXT("key Down"), TEXT("wait 2.5"), TEXT("shot car0"),
	};
	constexpr double MostPatience = 90.0;  // s
	TArrayView<const TCHAR* const> Chosen()
	{
		FString Which;
		FParse::Value(FCommandLine::Get(), TEXT("-menutest="), Which);
		return Which == TEXT("host") ? TArrayView<const TCHAR* const>(HostScript) : Which == TEXT("guest") ? TArrayView<const TCHAR* const>(GuestScript) : Which == TEXT("deck") ? TArrayView<const TCHAR* const>(DeckScript) : Which == TEXT("code") ? TArrayView<const TCHAR* const>(CodeScript) : Which == TEXT("career") ? TArrayView<const TCHAR* const>(CareerScript) : Which == TEXT("people") ? TArrayView<const TCHAR* const>(PeopleScript) : TArrayView<const TCHAR* const>(Script);
	}
	FKey Held;
	double Until = 0.0;
	double PatientTill = 0.0;
	FVector Marked = FVector::ZeroVector;
	int32 Hovering = 0;  // rows so far
	int32 HoversOver = 0;
	TArray<FVector2D> Spots;
	int32 Wrong = 0;
}

FString ADHGameMode::TestValue(const FString& Of) const
{
	UDHUserSettings* const Settings = UDHUserSettings::Get();
	const FDHChoices& It = Session->Choices;
	const double Away = Truck ? FVector::Dist(Truck->GetActorLocation(), Marked) : 0.0;
	if (Of == TEXT("page"))
	{
		return Menu ? Menu->Title() : FString(TEXT("-"));
	}
	if (Of == TEXT("name"))
	{
		return It.Name;
	}
	if (Of == TEXT("address"))
	{
		return It.Address;
	}
	const struct
	{
		const TCHAR* Name;
		EDHAction What;
		bool bPad;
	} Keys[] = {{TEXT("up"), EDHAction::ShiftUp, false}, {TEXT("down"), EDHAction::ShiftDown, false}, {TEXT("throttle"), EDHAction::Throttle, false}, {TEXT("uppad"), EDHAction::ShiftUp, true}, {TEXT("handpad"), EDHAction::Handbrake, true}, {TEXT("hornpad"), EDHAction::Horn, true}};
	for (const auto& Each : Keys)
	{
		if (Of == Each.Name)
		{
			return DHControls::Keys(Each.What, Each.bPad);
		}
	}
	const int32 Value = Of == TEXT("row") ? (Menu ? Menu->Row() : -1)
		: Of == TEXT("menu") ? Session->bInMenu
		: Of == TEXT("online") ? Net().Online()
		: Of == TEXT("coded") ? Net().LinkState() == FDHLink::EState::Ready
		: Of == TEXT("spelling") ? Menu && Menu->Spelling()
		: Of == TEXT("people") ? (Net().Hosting() ? int32(Net().Hosting()->players().size()) : 0)
		: Of == TEXT("found") ? Net().Found().Num()
		: Of == TEXT("in") ? Net().Visiting() && Net().Visiting()->in()
		: Of == TEXT("playing") ? Net().Visiting() && Net().Visiting()->playing()
		: Of == TEXT("car") ? It.Car
		: Of == TEXT("paint") ? It.Paint
		: Of == TEXT("driver") ? It.Person
		: Of == TEXT("tyres") ? It.Tyres
		: Of == TEXT("fitted") ? Cars[0]->Tyres()
		: Of == TEXT("best") ? int32(Session->Career().fitted)
		: Of == TEXT("paving") ? It.Paving
		: Of == TEXT("time") ? It.Time
		: Of == TEXT("weather") ? It.Weather
		: Of == TEXT("game") ? It.Game
		: Of == TEXT("bots") ? It.Bots
		: Of == TEXT("rough") ? It.Rough
		: Of == TEXT("cars") ? Cars.Num()
		: Of == TEXT("laps") ? It.RaceLaps()
		: Of == TEXT("circuit") ? It.Circuit
		: Of == TEXT("has") ? (Items_ ? int32(Items_->Mine().has) : -1)
		: Of == TEXT("uses") ? (Items_ ? Items_->Mine().uses : -1)
		: Of == TEXT("running") ? Derby().running()
		: Of == TEXT("timed") ? Derby().time() > 0.0
		: Of == TEXT("places") ? int32(Standings().size())
		: Of == TEXT("volume") ? FMath::RoundToInt(Settings->Volume * 100.0f)
		: Of == TEXT("crowd") ? FMath::RoundToInt(Settings->Crowd * 100.0f)
		: Of == TEXT("quality") ? Settings->Quality()
		: Of == TEXT("resolution") ? Settings->Resolution()
		: Of == TEXT("upscaler") ? int32(Settings->UpscalerNow())
		: Of == TEXT("fsr") ? DHPicture::FsrFrames() > 0
		: Of == TEXT("trouble") ? !DHPicture::FsrTrouble().IsEmpty()
		: Of == TEXT("sharpness") ? FMath::RoundToInt(Settings->Sharpness * 100.0f)
		: Of == TEXT("lessdelay") ? Settings->LessDelay
		: Of == TEXT("count") ? Settings->bCount
		: Of == TEXT("rays") ? Settings->bRays
		: Of == TEXT("blur") ? Settings->bMotionBlur
		: Of == TEXT("light") ? Settings->Levels().GlobalIlluminationQuality
		: Of == TEXT("rumble") ? FMath::RoundToInt(Settings->Rumble * 100.0f)
		: Of == TEXT("inside") ? Settings->bInside
		: Of == TEXT("seat") ? Cars[0]->Inside()
		: Of == TEXT("horn") ? Cars[0]->Honks()
		: Of == TEXT("paused") ? GetWorld()->IsPaused()
		: Of == TEXT("moved") ? Away > 100.0
		: Of == TEXT("jumped") ? Away > 300.0
		: Of == TEXT("manual") ? Settings->bManual
		: Of == TEXT("gear") ? Cars[0]->Status().Gear
		: Of == TEXT("listening") ? Menu && Menu->Listening()
		: Of == TEXT("money") ? Session->Career().money
		: Of == TEXT("owned") ? int32(Session->Career().cars.size())
		: Of == TEXT("offers") ? int32(Session->Career().lot.size())
		: Of == TEXT("events") ? int32(Session->Career().events.size())
		: Of == TEXT("played") ? Session->Career().played
		: Of == TEXT("career") ? InCareer()
		: Of == TEXT("mine") ? InCareer() && Session->Career().car() && Cars[0]->Style() == int32(Session->Career().car()->style) && Cars[0]->Bodywork().State().all_health() == Session->Career().car()->wear.health
		: Of == TEXT("settled") ? Settled()
		: Of == TEXT("held") ? Cars[0]->Status().HeldFor > 0.0
		: -99;
	return FString::FromInt(Value);
}

void ADHGameMode::RunMenuTest()
{
	const double Now = FPlatformTime::Seconds();
	if (Held.IsValid())
	{
		FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(Held, FModifierKeysState(), 0, false, 0, 0));
		Held = FKey();
		Until = Now + 0.12;
		return;
	}
	if (Now < Until || GFrameCounter < PictureFrame + 5)
	{
		return;
	}
	const TArrayView<const TCHAR* const> Steps = Chosen();
	if (Session->TestStep >= Steps.Num())
	{
		if (Session->TestStep == Steps.Num())
		{
			++Session->TestStep;
			const FString Report = FString::Printf(TEXT("%s: %d steps, %d wrong\n"), Wrong ? TEXT("FAILED") : TEXT("passed"), Steps.Num(), Wrong) + Session->TestReport;
			UE_LOG(LogDemolitionHill, Display, TEXT("menu test\n%s"), *Report);
			FFileHelper::SaveStringToFile(Report, *(TestFolder / TEXT("report.txt")));
			FPlatformMisc::RequestExit(false);
		}
		return;
	}
	const FString Line = Steps[Session->TestStep++];
	FString What, Rest;
	if (!Line.Split(TEXT(" "), &What, &Rest))
	{
		What = Line;
	}
	if (What == TEXT("wait"))
	{
		Until = Now + FCString::Atod(*Rest);
	}
	else if (What == TEXT("key"))
	{
		Held = FKey(*Rest);
		FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(Held, FModifierKeysState(), 0, false, 0, 0));
	}
	else if (What == TEXT("hold"))
	{
		FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(FKey(*Rest), FModifierKeysState(), 0, false, 0, 0));
	}
	else if (What == TEXT("let"))
	{
		FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(FKey(*Rest), FModifierKeysState(), 0, false, 0, 0));
	}
	else if (What == TEXT("type"))
	{
		for (const TCHAR Letter : Rest)
		{
			FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(Letter, FModifierKeysState(), 0, false));
		}
	}
	else if (What == TEXT("click") && Menu)
	{
		FString Row, Share;
		Rest.Split(TEXT(" "), &Row, &Share);
		const FVector2D At = Menu->Spot(FCString::Atoi(*Row), FCString::Atod(*Share));
		FSlateApplication& Slate = FSlateApplication::Get();
		const TSet<FKey> Down = {EKeys::LeftMouseButton};
		const FPointerEvent Press(0, 0, At, At, Down, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		const FPointerEvent Release(0, 0, At, At, TSet<FKey>(), EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
		Slate.ProcessMouseButtonDownEvent(nullptr, Press);
		Slate.ProcessMouseButtonUpEvent(Release);
		Until = Now + 0.25;
	}
	else if (What == TEXT("hover") && Menu)
	{
		const int32 Rows = Menu->Rows();
		if (Hovering == 0)
		{
			Spots.Reset();
			for (int32 i = 0; i < Rows; ++i)
			{
				Spots.Add(Menu->Spot(i, 0.3));
			}
		}
		for (int32 i = 0; i < Rows && Hovering > 0; ++i)
		{
			const double Moved = FVector2D::Distance(Menu->Spot(i, 0.3), Spots[i]);
			if (Moved > 0.5 || (i == HoversOver && Menu->Row() != i))
			{
				++Wrong;
				Session->TestReport += FString::Printf(TEXT("step %d: with the mouse on row %d row %d moved by %.1f, and row %d is chosen\n"), Session->TestStep, HoversOver, i, Moved, Menu->Row());
				UE_LOG(LogDemolitionHill, Warning, TEXT("menu: with the mouse on row %d row %d moved by %.1f"), HoversOver, i, Moved);
				break;
			}
		}
		if (Hovering <= Rows)
		{
			HoversOver = Hovering < Rows ? Hovering : FCString::Atoi(*Rest);
			const FPointerEvent Move(0, 0, Spots[HoversOver], Spots[HoversOver] - FVector2D(0.0, 9.0), TSet<FKey>(), FKey(), 0.0f, FModifierKeysState());
			FSlateApplication::Get().ProcessMouseMoveEvent(Move);
			++Hovering;
			--Session->TestStep;  // see what comes of it
			Until = Now + 0.08;
		}
		else
		{
			Hovering = 0;
		}
	}
	else if (What == TEXT("shot"))
	{
		PictureFrame = GFrameCounter;
		FScreenshotRequest::RequestScreenshot(TestFolder / (Rest + TEXT(".png")), true, false);
	}
	else if (What == TEXT("reload"))
	{
		// Out to a file of the test's own and back, as if the game had been started again.
		UDHUserSettings* Settings = UDHUserSettings::Get();
		const FString File = FPaths::ConvertRelativePathToFull(TestFolder / TEXT("settings.ini"));
		Settings->SaveConfig(CPF_Config, *File, GConfig, false);
		GConfig->Flush(true, File);
		Settings->ToDefaults();
		Settings->LoadConfig(nullptr, *File);
		DHControls::Clean(Settings->Bindings);
	}
	else if (What == TEXT("careerfile"))
	{
		// The same with the career.
		const std::string Was = Session->Career().save();
		Session->ForgetCareer();
		const bool bSame = Session->Career().save() == Was;
		// One that's broken is put aside, not written over, and there's a new one.
		const FString File = UDHSession::CareerFile();
		FFileHelper::SaveStringToFile(FString(UTF8_TO_TCHAR(Was.c_str())).Left(700), *File);
		Session->ForgetCareer();
		const bool bNew = Session->Career().played == 0 && Session->Career().money == dh::port::Career::kStartMoney;
		TArray<FString> Aside;
		IFileManager::Get().FindFiles(Aside, *(FPaths::GetPath(File) / TEXT("career-broken-*.txt")), true, false);
		const bool bBack = Session->Career().load(Was) && Session->KeepCareer();
		if (!bSame || !bNew || Aside.Num() != 1 || !bBack)
		{
			++Wrong;
			Session->TestReport += FString::Printf(TEXT("step %d: the career's file: read back %d, a new one %d, %d put aside, written %d\n"), Session->TestStep, bSame, bNew, Aside.Num(), bBack);
		}
	}
	else if (What == TEXT("give") && Items_)
	{
		FScopeLock Hold(&Field->Lock);
		Field->Arcade.give(Field->Me, static_cast<dh::port::Loot>(FCString::Atoi(*Rest)));
	}
	else if (What == TEXT("mark"))
	{
		Marked = Truck ? Truck->GetActorLocation() : FVector::ZeroVector;
	}
	else if (What == TEXT("until"))
	{
		FString Name, Wanted;
		Rest.Split(TEXT(" "), &Name, &Wanted);
		PatientTill = PatientTill > 0.0 ? PatientTill : Now + MostPatience;
		const FString Is = TestValue(Name);
		if (Is == Wanted)
		{
			PatientTill = 0.0;
		}
		else if (Now < PatientTill)
		{
			--Session->TestStep;  // look again
		}
		else
		{
			PatientTill = 0.0;
			++Wrong;
			Session->TestReport += FString::Printf(TEXT("step %d: %s was never %s; it is %s\n"), Session->TestStep, *Name, *Wanted, *Is);
		}
	}
	else if (What == TEXT("is"))
	{
		FString Name, Wanted;
		Rest.Split(TEXT(" "), &Name, &Wanted);
		const FString Is = TestValue(Name);
		if (Is != Wanted)
		{
			++Wrong;
			Session->TestReport += FString::Printf(TEXT("step %d: %s is %s, not %s\n"), Session->TestStep, *Name, *Is, *Wanted);
		}
	}
}
