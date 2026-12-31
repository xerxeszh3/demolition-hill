// SPDX-License-Identifier: GPL-3.0-or-later
// -menutest: goes through the menus by keyboard, looks at what comes of it
// and takes pictures. -menutest=host and -menutest=guest, started together, do
// that to each other: finding a game, joining, leaving in the middle of a
// round, coming back, the lobby after a round and the host going away.
// -menutest=career does only the career part of the first.
// -menutest=people takes a picture of every driver.
// -menutest=mods adds the example, wears every paint job, tries odd cars and
// files that are no good, and races.
#include "DHGameMode.h"

#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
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
#include "DHMods.h"
#include "DHNet.h"
#include "DHPicture.h"
#include "DHSettings.h"
#include "DHSound.h"
#include "DHTrack.h"
#include "DHTrackMap.h"
#include "DHTracks.h"
#include "DHUpdates.h"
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
		TEXT("click 3 0.96"), TEXT("is row 3"), TEXT("is car 1"), TEXT("click 3 0.5"), TEXT("is car 0"), TEXT("click 17 0.1"), TEXT("is page SETTINGS"),
		TEXT("click 4 0.656"), TEXT("is row 4"), TEXT("is crowd 50"), TEXT("click 4 0.05"), TEXT("is crowd 50"), TEXT("click 9 0.1"), TEXT("is page DEMO HILL"), TEXT("is row 17"),
		TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 0"),
		TEXT("key Up"), TEXT("is row 19"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 1"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 3"),
		TEXT("key Right"), TEXT("key Right"), TEXT("is car 2"), TEXT("wait 1.5"), TEXT("shot 02-wagon"),
		TEXT("key Down"), TEXT("key Left"), TEXT("is paint 10"), TEXT("key Right"), TEXT("key Right"), TEXT("key Right"), TEXT("is paint 2"), TEXT("wait 1"), TEXT("shot 03-paint"),
		TEXT("key Down"), TEXT("is row 5"), TEXT("is driver 1"), TEXT("wait 2.5"), TEXT("shot 03-driver"), TEXT("key Right"), TEXT("is driver 2"), TEXT("wait 1"), TEXT("shot 03-another"), TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("is driver 10"), TEXT("key Right"), TEXT("key Right"), TEXT("is driver 1"), TEXT("key Down"), TEXT("is row 6"), TEXT("is manual 0"), TEXT("key Right"), TEXT("is manual 1"), TEXT("wait 0.3"), TEXT("shot 03-manual"), TEXT("key Left"), TEXT("is manual 0"), TEXT("key Down"), TEXT("is row 7"), TEXT("is tyres 0"), TEXT("key Right"), TEXT("is tyres 1"), TEXT("wait 3"), TEXT("shot 03-dirt"), TEXT("key Right"), TEXT("wait 0.5"), TEXT("shot 03-mud"), TEXT("key Right"), TEXT("wait 0.5"), TEXT("shot 03-slicks"), TEXT("key Right"), TEXT("wait 0.5"), TEXT("shot 03-rain"), TEXT("key Right"), TEXT("is tyres 5"), TEXT("wait 0.5"), TEXT("shot 03-snow"), TEXT("key Right"), TEXT("is tyres 0"), TEXT("key Left"), TEXT("is tyres 5"), TEXT("key Down"), TEXT("key Right"), TEXT("wait 8"), TEXT("is paving 1"), TEXT("is row 8"), TEXT("is car 2"), TEXT("shot 04-asphalt"),
		TEXT("key Down"), TEXT("key Right"), TEXT("wait 8"), TEXT("is time 1"), TEXT("is row 9"), TEXT("shot 05-day"),
		TEXT("key Up"), TEXT("key Right"), TEXT("wait 0.2"), TEXT("key Down"), TEXT("key Left"), TEXT("wait 8"), TEXT("is paving 2"), TEXT("is time 0"), TEXT("shot 06-snow"),
		TEXT("key Down"), TEXT("key Right"), TEXT("wait 8"), TEXT("is weather 1"), TEXT("is row 10"), TEXT("shot 06-heavy"), TEXT("key Right"), TEXT("is weather 2"), TEXT("key Right"), TEXT("wait 8"), TEXT("is weather 0"),
		TEXT("key Down"), TEXT("key Right"), TEXT("is game 1"), TEXT("is row 11"), TEXT("wait 0.3"),
		TEXT("key Down"), TEXT("is row 12"), TEXT("is drawn "), TEXT("key Right"), TEXT("wait 0.3"), TEXT("is drawn *Lucky Horseshoe"), TEXT("shot 06-drawn"), TEXT("key Left"), TEXT("is drawn "), TEXT("key Down"), TEXT("is row 13"), TEXT("key Right"), TEXT("is laps 10"), TEXT("key Left"), TEXT("key Left"), TEXT("is laps 3"), TEXT("shot 06-laps"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 7"), TEXT("wait 3"), TEXT("shot 06-longest"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 13"), TEXT("click 13 0.96"), TEXT("is laps 5"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page SETTINGS"), TEXT("key Escape"), TEXT("is row 19"), TEXT("click 11 0.96"), TEXT("is game 2"), TEXT("is row 11"), TEXT("shot 06-eight"), TEXT("click 11 0.96"), TEXT("is game 3"), TEXT("is row 11"), TEXT("wait 0.3"), TEXT("shot 06-derby"), TEXT("click 11 0.96"), TEXT("is game 4"), TEXT("is row 11"), TEXT("wait 0.3"), TEXT("shot 06-road"), TEXT("click 11 0.96"), TEXT("is game 5"), TEXT("is row 11"), TEXT("is circuit 0"), TEXT("is laps 3"), TEXT("wait 0.3"), TEXT("shot 06-arcade"), TEXT("key Down"), TEXT("is row 12"), TEXT("key Right"), TEXT("wait 1"), TEXT("is circuit 1"), TEXT("is laps 11"), TEXT("shot 06-circuit"), TEXT("key Right"), TEXT("key Right"), TEXT("is circuit 3"), TEXT("key Right"), TEXT("is drawn *Lucky Horseshoe"), TEXT("is laps 3"), TEXT("key Right"), TEXT("key Right"), TEXT("is drawn *Timberline"), TEXT("key Right"), TEXT("is drawn "), TEXT("is circuit 0"), TEXT("is laps 3"), TEXT("key Down"), TEXT("key Left"), TEXT("is laps 2"), TEXT("key Up"), TEXT("key Right"), TEXT("key Left"), TEXT("is laps 3"), TEXT("click 11 0.96"), TEXT("is game 0"), TEXT("is row 11"),
		TEXT("key Down"), TEXT("key Left"), TEXT("is bots 6"),
		TEXT("key Down"), TEXT("is rough 1"), TEXT("key Right"), TEXT("is rough 2"), TEXT("wait 0.3"), TEXT("shot 06-mean"), TEXT("key Right"), TEXT("is rough 0"), TEXT("key Right"), TEXT("is rough 1"), TEXT("is row 13"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page SETTINGS"), TEXT("key Left"), TEXT("is volume 75"), TEXT("wait 0.5"), TEXT("shot 07-settings"),
		TEXT("key Up"), TEXT("is row 9"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 5"), TEXT("key Left"), TEXT("is rumble 95"), TEXT("key Down"), TEXT("is row 6"), TEXT("is inside 0"), TEXT("key Right"), TEXT("is inside 1"), TEXT("wait 0.3"), TEXT("shot 07-view"), TEXT("key Right"), TEXT("is inside 0"), TEXT("key Down"), TEXT("is row 7"), TEXT("key Enter"), TEXT("is page GRAPHICS"), TEXT("is row 0"), TEXT("is quality 3"), TEXT("wait 0.3"), TEXT("shot 07-graphics"),
		TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("is quality 0"), TEXT("wait 4"), TEXT("shot 08-low"),
		TEXT("key Right"), TEXT("wait 3"), TEXT("shot 09-medium"), TEXT("key Right"), TEXT("wait 3"), TEXT("shot 10-high"), TEXT("key Right"), TEXT("is quality 3"),
		// The upscalers, from the plain to the finest; it takes a card that can do FSR 3 at least.
		TEXT("key Down"), TEXT("is row 1"), TEXT("is upscaler 0"), TEXT("is fsr 0"), TEXT("key Right"), TEXT("is upscaler 1"), TEXT("wait 3"), TEXT("is fsr 1"), TEXT("is trouble 0"), TEXT("shot 10-fsr"), TEXT("key Down"), TEXT("key Right"), TEXT("is resolution 33"), TEXT("wait 2"), TEXT("shot 10-fsr33"), TEXT("key Right"), TEXT("is resolution 50"), TEXT("wait 1"), TEXT("key Right"), TEXT("is resolution 59"), TEXT("wait 1"), TEXT("key Right"), TEXT("is resolution 67"), TEXT("wait 2"), TEXT("shot 10-fsr67"), TEXT("is trouble 0"), TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("key Left"), TEXT("is resolution 0"),
		TEXT("key Up"), TEXT("key Right"), TEXT("is upscaler 2"), TEXT("wait 2"), TEXT("shot 10-taa"), TEXT("key Right"), TEXT("is upscaler 0"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 3"), TEXT("key Right"), TEXT("is sharpness 5"), TEXT("key Left"), TEXT("is sharpness 0"), TEXT("key Down"), TEXT("is row 4"), TEXT("wait 0.3"), TEXT("shot 10-delay"), TEXT("key Right"), TEXT("is lessdelay 1"), TEXT("wait 1"), TEXT("key Left"), TEXT("is lessdelay 0"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 8"), TEXT("key Right"), TEXT("is count 1"), TEXT("key Right"), TEXT("is count 0"),
		TEXT("key Down"), TEXT("is row 9"), TEXT("key Enter"), TEXT("is page ADVANCED"), TEXT("is row 0"), TEXT("is rays 1"), TEXT("wait 0.3"), TEXT("shot 10-advanced"), TEXT("key Right"), TEXT("is rays 0"), TEXT("wait 3"), TEXT("shot 10-norays"), TEXT("key Right"), TEXT("is rays 1"), TEXT("key Down"), TEXT("is blur 1"), TEXT("key Right"), TEXT("is blur 0"), TEXT("key Right"), TEXT("is blur 1"), TEXT("key Down"), TEXT("is row 2"), TEXT("key Left"), TEXT("is light 2"), TEXT("is quality -1"), TEXT("wait 0.3"), TEXT("key Escape"), TEXT("is page GRAPHICS"), TEXT("is row 9"), TEXT("shot 10-mixed"), TEXT("key Enter"), TEXT("key Down"), TEXT("key Down"), TEXT("key Right"), TEXT("is light 3"), TEXT("is quality 3"), TEXT("key Escape"), TEXT("key Escape"), TEXT("is page SETTINGS"), TEXT("is row 7"),
		TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("is row 17"),
		TEXT("key Down"), TEXT("key Enter"), TEXT("is page CREDITS"), TEXT("wait 1"), TEXT("shot 11-credits"), TEXT("key PageDown"), TEXT("key PageDown"), TEXT("wait 0.5"), TEXT("shot 12-credits"),
		TEXT("key Gamepad_FaceButton_Right"), TEXT("is page DEMO HILL"), TEXT("is row 18"),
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
		TEXT("until page DEMO HILL"), TEXT("is row 0"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 17"), TEXT("key Enter"), TEXT("is page SETTINGS"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 8"), TEXT("key Enter"), TEXT("is page CONTROLS"), TEXT("is row 0"), TEXT("key Down"), TEXT("is row 1"), TEXT("is help 1"), TEXT("key Right"), TEXT("is help 2"), TEXT("key Right"), TEXT("is help 0"), TEXT("key Right"), TEXT("is help 1"), TEXT("wait 0.3"), TEXT("shot 26-controls"),
		TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 7"), TEXT("is up E"), TEXT("key Enter"), TEXT("is listening 1"), TEXT("wait 0.3"), TEXT("shot 27-listening"), TEXT("key P"), TEXT("is listening 0"), TEXT("is row 7"), TEXT("is up P"), TEXT("is down Q"),
		TEXT("key Enter"), TEXT("key Escape"), TEXT("is listening 0"), TEXT("is page CONTROLS"), TEXT("is up P"), TEXT("key Enter"), TEXT("key Enter"), TEXT("is listening 0"), TEXT("is up P"), TEXT("wait 0.3"), TEXT("shot 28-taken"), TEXT("key Enter"), TEXT("key Q"), TEXT("is up Q"), TEXT("is down P"),
		TEXT("key Enter"), TEXT("key W"), TEXT("is up W"), TEXT("is throttle Up"), TEXT("key Enter"), TEXT("key Gamepad_FaceButton_Left"), TEXT("is uppad X"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is listening 1"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is uppad A"), TEXT("is handpad X"), TEXT("is hornpad RB"), TEXT("wait 0.3"), TEXT("shot 29-swapped"),
		TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 15"), TEXT("key Enter"), TEXT("is up E"), TEXT("is down Q"), TEXT("is throttle W or Up"), TEXT("is uppad RB"), TEXT("is handpad A"), TEXT("click 7 0.9"), TEXT("is listening 1"), TEXT("key P"), TEXT("is up P"), TEXT("click 0 0.96"), TEXT("is manual 1"), TEXT("reload"), TEXT("is up P"), TEXT("is down Q"), TEXT("is throttle W or Up"), TEXT("is uppad RB"), TEXT("is manual 1"),
		TEXT("key Escape"), TEXT("is page SETTINGS"), TEXT("is row 8"), TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("is row 17"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 0"), TEXT("key Enter"),
		TEXT("wait 8"), TEXT("until held 0"), TEXT("is menu 0"), TEXT("wait 0.5"), TEXT("is gear 1"), TEXT("shot 30-manual"), TEXT("key P"), TEXT("wait 0.3"), TEXT("is gear 2"), TEXT("key E"), TEXT("wait 0.3"), TEXT("is gear 2"), TEXT("key Q"), TEXT("wait 0.3"), TEXT("is gear 1"), TEXT("key Q"), TEXT("wait 0.3"), TEXT("is gear 0"), TEXT("key Q"), TEXT("wait 0.3"), TEXT("is gear -1"), TEXT("key Q"), TEXT("wait 0.3"), TEXT("is gear -1"), TEXT("shot 31-reverse"),
		TEXT("key Gamepad_RightShoulder"), TEXT("wait 0.3"), TEXT("is gear 0"), TEXT("key Gamepad_RightShoulder"), TEXT("wait 0.3"), TEXT("is gear 1"), TEXT("key G"), TEXT("wait 0.3"), TEXT("is manual 0"), TEXT("shot 32-automatic"), TEXT("key Gamepad_DPad_Up"), TEXT("wait 0.3"), TEXT("is manual 1"), TEXT("shot 33-gamepad"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page PAUSED"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 8"), TEXT("is menu 1"), TEXT("is manual 1"), TEXT("is up P"),
		DH_CAREER_STEPS
	};
	// Driven with the keys: up to speed backwards, and from there into first; reverse asked for too early; the automatic out
	// of reverse with its brake on; and a shift that nobody wants from it.
	const TCHAR* const DriveScript[] = {
		TEXT("wait 7"), TEXT("until page DEMO HILL"), TEXT("is row 0"), TEXT("key Enter"), TEXT("wait 8"), TEXT("until held 0"), TEXT("is menu 0"), TEXT("is manual 0"), TEXT("is ignored 0"), TEXT("key E"), TEXT("wait 0.3"), TEXT("is ignored 1"), TEXT("is manual 0"), TEXT("shot 01-ignored"), TEXT("key G"), TEXT("wait 0.3"), TEXT("is manual 1"), TEXT("is gear 1"),
		TEXT("key Q"), TEXT("wait 0.3"), TEXT("key Q"), TEXT("until gear -1"), TEXT("hold W"), TEXT("until way -1"), TEXT("wait 0.7"), TEXT("shot 02-backwards"), TEXT("let W"), TEXT("key E"), TEXT("key E"), TEXT("wait 0.4"), TEXT("is gear 1"), TEXT("hold W"), TEXT("until way 1"), TEXT("shot 03-first"), TEXT("is gear 1"), TEXT("is refused 0"), TEXT("wait 1.2"), TEXT("let W"),
		TEXT("key Q"), TEXT("wait 0.05"), TEXT("key Q"), TEXT("wait 0.3"), TEXT("is waits 1"), TEXT("is gear 0"), TEXT("shot 04-waiting"), TEXT("hold S"), TEXT("until way 0"), TEXT("until gear -1"), TEXT("let S"), TEXT("is waits 0"), TEXT("is refused 0"), TEXT("hold W"), TEXT("until way -1"), TEXT("let W"),
		TEXT("key E"), TEXT("key E"), TEXT("hold W"), TEXT("until way 1"), TEXT("let W"), TEXT("hold S"), TEXT("until way 0"), TEXT("let S"), TEXT("key G"), TEXT("wait 0.3"), TEXT("is manual 0"),
		TEXT("hold S"), TEXT("until way -1"), TEXT("is gear -1"), TEXT("let S"), TEXT("hold W"), TEXT("until way 1"), TEXT("let W"), TEXT("is gear 1"), TEXT("shot 05-automatic"),
		TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page PAUSED")
	};
	const TCHAR* const CareerScript[] = {
		TEXT("wait 7"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Right"), TEXT("key Right"), TEXT("is car 2"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"),
		DH_CAREER_STEPS
	};
	// The track editor: by mouse, by keys, on a gamepad; a test drive, a file and a race on it.
	const TCHAR* const EditorScript[] = {
		TEXT("wait 7"), TEXT("is page DEMO HILL"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("is row 14"), TEXT("wait 0.3"), TEXT("shot 01-main"), TEXT("key Enter"), TEXT("is page TRACKS"), TEXT("is row 0"), TEXT("is tracks 3"), TEXT("is looking *Lucky Horseshoe"), TEXT("wait 0.3"), TEXT("shot 02-list"), TEXT("key Right"), TEXT("is looking *Rattlesnake"), TEXT("wait 0.3"), TEXT("shot 03-snake"), TEXT("key Right"), TEXT("is looking *Timberline"), TEXT("wait 0.3"), TEXT("shot 04-timber"), TEXT("key Right"), TEXT("is looking *Lucky Horseshoe"), TEXT("key Left"), TEXT("is looking *Timberline"),
		// a new one, by mouse: corners dragged, added, taken away, bends, the start line, all of it undone and done again
		TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 3"), TEXT("key Enter"), TEXT("is page DRAWING BOARD"), TEXT("is row 0"), TEXT("is corners 4"), TEXT("is good 1"), TEXT("is changed 0"), TEXT("wait 0.3"), TEXT("shot 05-new"),
		TEXT("press corner 0"), TEXT("drag 150 170"), TEXT("drag 180 190"), TEXT("is holding 1"), TEXT("shot 06-dragging"), TEXT("drop 180 190"), TEXT("is holding 0"), TEXT("is corner0 180,190"), TEXT("is changed 1"), TEXT("is good 1"), TEXT("is onmap 1"),
		TEXT("press -30 20"), TEXT("drop -30 20"), TEXT("is corners 5"), TEXT("wait 0.3"), TEXT("shot 07-added"), TEXT("ctrl Z"), TEXT("is corners 4"), TEXT("ctrl Z"), TEXT("is changed 0"), TEXT("ctrl Z"), TEXT("wait 0.3"), TEXT("shot 08-undone"), TEXT("ctrl Y"), TEXT("ctrl Y"), TEXT("is corners 5"), TEXT("is corner0 180,190"),
		TEXT("press corner 2"), TEXT("drop corner 2"), TEXT("is corners 5"), TEXT("ctrl Z"), TEXT("is corners 4"), TEXT("ctrl Y"), TEXT("is corners 5"),
		TEXT("right corner 4"), TEXT("is corners 4"), TEXT("ctrl Z"), TEXT("is corners 5"), TEXT("right 0 -240"), TEXT("is corners 5"),
		TEXT("point corner 0"), TEXT("is radius0 45"), TEXT("key E"), TEXT("key E"), TEXT("key E"), TEXT("is radius0 51"), TEXT("ctrl Z"), TEXT("ctrl Z"), TEXT("is radius0 47"), TEXT("ctrl Y"), TEXT("ctrl Y"), TEXT("wheel 2"), TEXT("wheel 2"), TEXT("wait 0.3"), TEXT("shot 09-closer"), TEXT("key F"), TEXT("wait 0.3"), TEXT("shot 10-fitted"), TEXT("key F"),
		TEXT("press line"), TEXT("drop 0 -110"), TEXT("wait 0.3"), TEXT("shot 11-line"), TEXT("ctrl Z"),
		// trouble: no test drive, but it can be saved
		TEXT("press corner 0"), TEXT("drop -90 -90"), TEXT("is good 0"), TEXT("wait 0.3"), TEXT("shot 12-trouble"), TEXT("key F5"), TEXT("wait 0.3"), TEXT("is menu 1"), TEXT("is page DRAWING BOARD"), TEXT("shot 13-not-yet"), TEXT("ctrl Z"), TEXT("is good 1"),
		// by keys: to the next corner, picked up, moved, put down; another moved and let go of with Escape
		TEXT("key Tab"), TEXT("is picked 0"), TEXT("key SpaceBar"), TEXT("is holding 1"), TEXT("key Right"), TEXT("key Right"), TEXT("key Down"), TEXT("wait 0.3"), TEXT("shot 14-keys"), TEXT("key Enter"), TEXT("is holding 0"), TEXT("is corner0 190,195"), TEXT("key SpaceBar"), TEXT("key Right"), TEXT("key Escape"), TEXT("is holding 0"), TEXT("is corner0 190,195"), TEXT("is page DRAWING BOARD"), TEXT("is onmap 1"), TEXT("key Escape"), TEXT("is onmap 0"), TEXT("is page DRAWING BOARD"),
		// what stands beside it: put down, moved, turned, taken away, on the road by mistake; one of each; and by keys
		TEXT("press 230 0"), TEXT("drop 230 0"), TEXT("ctrl Z"), TEXT("is onmap 1"), TEXT("is things 0"), TEXT("is tool -1"), TEXT("key T"), TEXT("is tool 0"), TEXT("point 230 0"), TEXT("wait 0.3"), TEXT("shot 14-scenery"), TEXT("press 230 0"), TEXT("drop 230 0"), TEXT("is things 1"), TEXT("is thing0 230,0"), TEXT("is holding 0"), TEXT("press thing 0"), TEXT("drag 233 10"), TEXT("drag 235 21"), TEXT("is holding 1"), TEXT("drop 235 21"), TEXT("is holding 0"), TEXT("is thing0 235,21"), TEXT("is things 1"), TEXT("key N"), TEXT("is tool 1"), TEXT("key N"), TEXT("is tool 2"), TEXT("press 235 -40"), TEXT("drop 235 -40"), TEXT("is things 2"), TEXT("is good 1"), TEXT("point thing 1"), TEXT("key E"), TEXT("wait 0.3"), TEXT("shot 14-booth"), TEXT("right thing 0"), TEXT("is things 1"), TEXT("ctrl Z"), TEXT("is things 2"), TEXT("is thing0 235,21"), TEXT("press thing 1"), TEXT("drop 0 -120"), TEXT("is good 0"), TEXT("wait 0.3"), TEXT("shot 14-on-the-road"), TEXT("ctrl Z"), TEXT("is good 1"), TEXT("is thing1 235,-40"), TEXT("key N"), TEXT("is tool 3"), TEXT("press 230 -80"), TEXT("drop 230 -80"), TEXT("is things 3"), TEXT("key N"), TEXT("is tool 4"), TEXT("press 230 -120"), TEXT("drop 230 -120"), TEXT("is things 4"), TEXT("key N"), TEXT("is tool 5"), TEXT("press 200 -200"), TEXT("drop 200 -200"), TEXT("is things 5"), TEXT("key N"), TEXT("is tool 6"), TEXT("press 160 -200"), TEXT("drop 160 -200"), TEXT("is things 6"), TEXT("key N"), TEXT("is tool 7"), TEXT("press 120 -200"), TEXT("drop 120 -200"), TEXT("is things 7"), TEXT("key N"), TEXT("is tool 8"), TEXT("press 80 -200"), TEXT("drop 80 -200"), TEXT("is things 8"), TEXT("key N"), TEXT("is tool 9"), TEXT("press 40 -200"), TEXT("drop 40 -200"), TEXT("is things 9"), TEXT("key N"), TEXT("is tool 10"), TEXT("press 0 -200"), TEXT("drop 0 -200"), TEXT("is things 10"), TEXT("key N"), TEXT("is tool 11"), TEXT("press -40 -200"), TEXT("drop -40 -200"), TEXT("is things 11"), TEXT("key N"), TEXT("is tool 12"), TEXT("press -80 -200"), TEXT("drop -80 -200"), TEXT("is things 12"), TEXT("is good 1"), TEXT("point 0 0"), TEXT("wait 0.5"), TEXT("shot 14-all"), TEXT("key Tab"), TEXT("is pickedthing 0"), TEXT("key SpaceBar"), TEXT("is holding 1"), TEXT("key Right"), TEXT("key Enter"), TEXT("is holding 0"), TEXT("is thing0 240,21"), TEXT("key SpaceBar"), TEXT("key Down"), TEXT("key Escape"), TEXT("is holding 0"), TEXT("is thing0 240,21"), TEXT("key Delete"), TEXT("is things 11"), TEXT("ctrl Z"), TEXT("is things 12"), TEXT("key L"), TEXT("is tool 12"), TEXT("key T"), TEXT("is tool -1"), TEXT("is corners 5"), TEXT("key Escape"), TEXT("is onmap 0"), TEXT("is page DRAWING BOARD"),
		// the rows beside it
		TEXT("is row 0"), TEXT("key Down"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("key BackSpace"), TEXT("type Sons: 1/2 *"), TEXT("is trackname Sons: 1/2 *"), TEXT("key Down"), TEXT("key Right"), TEXT("key Right"), TEXT("is width 20"), TEXT("key Down"), TEXT("key Left"), TEXT("is banking 4"), TEXT("key Down"), TEXT("key Right"), TEXT("is scenery 1"), TEXT("key Left"), TEXT("key Left"), TEXT("is scenery 2"), TEXT("wait 0.3"), TEXT("shot 15-rows"), TEXT("key Down"), TEXT("is row 5"), TEXT("key Right"), TEXT("is tool 0"), TEXT("key Left"), TEXT("is tool -1"), TEXT("key Left"), TEXT("is tool 12"), TEXT("key Right"), TEXT("is tool -1"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 8"), TEXT("key Enter"), TEXT("is scenery 0"), TEXT("key Down"), TEXT("key Enter"), TEXT("is scenery 2"),
		// the test drive and back
		TEXT("key F5"), TEXT("wait 1"), TEXT("until menu 0"), TEXT("until held 0"), TEXT("is trying 1"), TEXT("is made 1"), TEXT("is cars 6"), TEXT("wait 1"), TEXT("shot 16-driving"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page PAUSED"), TEXT("shot 17-paused"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 1"), TEXT("until page DRAWING BOARD"), TEXT("is menu 1"), TEXT("is trying 0"), TEXT("is corners 5"), TEXT("is things 12"), TEXT("is scenery 2"), TEXT("is changed 1"), TEXT("is trackname Sons: 1/2 *"), TEXT("wait 1"), TEXT("ctrl Z"), TEXT("is scenery 0"), TEXT("ctrl Y"), TEXT("is scenery 2"),
		// not left by accident; what's on the board outlives the game
		TEXT("key Escape"), TEXT("is page DRAWING BOARD"), TEXT("wait 0.3"), TEXT("shot 18-sure"), TEXT("ctrl S"), TEXT("is changed 0"), TEXT("is drawn Sons 12"), TEXT("is game 1"), TEXT("wait 0.3"), TEXT("shot 19-saved"),
		TEXT("press corner 1"), TEXT("drop 170 -180"), TEXT("is changed 1"), TEXT("wait 5"), TEXT("draft"), TEXT("key Escape"), TEXT("key Escape"), TEXT("is page DRAWING BOARD"), TEXT("key Escape"), TEXT("is page TRACKS"), TEXT("is tracks 4"), TEXT("is looking Sons 12"), TEXT("is trackname Sons: 1/2 *"), TEXT("wait 0.3"), TEXT("shot 20-mine"), TEXT("trackfiles"),
		// on a gamepad
		TEXT("key Gamepad_DPad_Down"), TEXT("key Gamepad_DPad_Down"), TEXT("is row 2"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is page DRAWING BOARD"), TEXT("is corners 5"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is onmap 1"), TEXT("key Tab"), TEXT("is picked 0"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is holding 1"), TEXT("stick Gamepad_LeftX 1"), TEXT("wait 0.1"), TEXT("stick Gamepad_LeftX 0"), TEXT("wait 0.3"), TEXT("shot 21-pad"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is holding 0"), TEXT("is changed 1"), TEXT("key Gamepad_RightShoulder"), TEXT("is radius0 53"), TEXT("key Gamepad_DPad_Left"), TEXT("is radius0 51"), TEXT("key Gamepad_DPad_Left"), TEXT("is changed 0"), TEXT("key Gamepad_DPad_Right"), TEXT("is changed 1"), TEXT("stick Gamepad_RightTriggerAxis 1"), TEXT("wait 0.5"), TEXT("stick Gamepad_RightTriggerAxis 0"), TEXT("stick Gamepad_RightX -1"), TEXT("wait 0.3"), TEXT("stick Gamepad_RightX 0"), TEXT("wait 0.3"), TEXT("shot 22-pad-near"), TEXT("key Gamepad_FaceButton_Top"), TEXT("is corners 4"), TEXT("key Gamepad_DPad_Left"), TEXT("is corners 5"), TEXT("key Gamepad_DPad_Left"), TEXT("is changed 0"),
		TEXT("is things 12"), TEXT("key Gamepad_LeftThumbstick"), TEXT("is tool 0"), TEXT("key Gamepad_RightThumbstick"), TEXT("is tool 1"), TEXT("key Gamepad_FaceButton_Bottom"), TEXT("is things 13"), TEXT("is holding 0"), TEXT("key Gamepad_RightShoulder"), TEXT("wait 0.3"), TEXT("shot 22-pad-scenery"), TEXT("key Gamepad_FaceButton_Top"), TEXT("is things 12"), TEXT("key Gamepad_DPad_Left"), TEXT("is things 13"), TEXT("key Gamepad_DPad_Left"), TEXT("key Gamepad_DPad_Left"), TEXT("is things 12"), TEXT("is changed 0"), TEXT("key Gamepad_LeftThumbstick"), TEXT("is tool -1"),
		TEXT("key Gamepad_FaceButton_Right"), TEXT("is onmap 0"), TEXT("key Gamepad_FaceButton_Right"), TEXT("is page TRACKS"),
		// into a race on it, and an arcade race on one that comes with the game
		TEXT("key Down"), TEXT("is row 1"), TEXT("key Enter"), TEXT("is page DEMO HILL"), TEXT("is row 0"), TEXT("is game 1"), TEXT("wait 0.3"), TEXT("shot 23-chosen"), TEXT("key Enter"), TEXT("wait 1"), TEXT("until menu 0"), TEXT("until held 0"), TEXT("is made 1"), TEXT("is trying 0"), TEXT("is places 8"), TEXT("wait 2"), TEXT("shot 24-race"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 1"), TEXT("until page DEMO HILL"), TEXT("is drawn Sons 12"),
		// thrown away: it's no circuit any more
		TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Up"), TEXT("key Enter"), TEXT("is page TRACKS"), TEXT("is looking Sons 12"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 4"), TEXT("key Enter"), TEXT("is tracks 4"), TEXT("wait 0.3"), TEXT("shot 25-delete"), TEXT("key Enter"), TEXT("is tracks 3"), TEXT("is drawn "), TEXT("wait 0.3"), TEXT("shot 26-gone"), TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("is row 16"),
	};
	const TCHAR* const HostScript[] = {
		TEXT("wait 7"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page LOBBY"), TEXT("until people 2"), TEXT("wait 1"), TEXT("is row 0"), TEXT("shot 1-lobby"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("key Down"), TEXT("is row 9"), TEXT("key Left"), TEXT("is game 5"), TEXT("wait 5"), TEXT("shot 1-arcade"),
		// one that the guest hasn't got, with things beside it
		TEXT("onetrack"), TEXT("to Circuit"), TEXT("key Right"), TEXT("key Right"), TEXT("key Right"), TEXT("key Right"), TEXT("is drawn Host track"), TEXT("wait 12"), TEXT("shot 1-drawn"), TEXT("key Up"), TEXT("is row 9"), TEXT("key Right"), TEXT("is game 0"), TEXT("to Start"), TEXT("is row 0"), TEXT("key Enter"),
		TEXT("wait 1"), TEXT("until menu 0"), TEXT("until held 0"), TEXT("is cars 9"),
		// the guest leaves, and comes back while we play
		TEXT("until people 1"), TEXT("wait 1"), TEXT("is menu 0"), TEXT("is cars 9"), TEXT("until people 2"), TEXT("wait 4"), TEXT("is menu 0"),
		TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page MENU"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 1"), TEXT("until held 1"), TEXT("until held 0"), TEXT("is cars 9"), TEXT("wait 4"), TEXT("shot 2-together"),
		TEXT("key Escape"), TEXT("wait 0.3"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("wait 1"), TEXT("until menu 1"), TEXT("until page LOBBY"), TEXT("is people 2"), TEXT("wait 7"), TEXT("is people 2"),
		TEXT("key Up"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("is online 0"),
	};
	const TCHAR* const GuestScript[] = {
		TEXT("wait 7"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("until found 1"), TEXT("wait 0.3"), TEXT("is row 0"), TEXT("key Up"), TEXT("is row 5"), TEXT("key Up"), TEXT("is row 4"), TEXT("shot 1-found"), TEXT("key Enter"), TEXT("is page LOBBY"), TEXT("until in 1"), TEXT("wait 0.5"), TEXT("is playing 0"), TEXT("shot 2-lobby"), TEXT("wait 4.5"), TEXT("shot 2-arcade"),
		TEXT("is tracks 3"), TEXT("until offered 1"), TEXT("wait 0.5"), TEXT("to Keep the track"), TEXT("shot 2-keep"), TEXT("key Enter"), TEXT("is offered 0"), TEXT("is tracks 4"), TEXT("wait 0.5"), TEXT("shot 2-kept"),
		TEXT("until menu 0"), TEXT("wait 1"), TEXT("until held 0"), TEXT("is cars 9"), TEXT("wait 4"), TEXT("shot 3-playing"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("is page MENU"), TEXT("is paused 0"), TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"),
		TEXT("wait 1"), TEXT("until menu 1"), TEXT("until page DEMO HILL"), TEXT("wait 3"), TEXT("is online 0"),
		TEXT("key Down"), TEXT("key Down"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("until found 1"), TEXT("wait 0.3"), TEXT("key Up"), TEXT("key Up"), TEXT("key Enter"), TEXT("until in 1"), TEXT("wait 0.5"), TEXT("is playing 1"), TEXT("is menu 1"), TEXT("shot 4-waiting"),
		TEXT("until menu 0"), TEXT("wait 1"), TEXT("until held 0"), TEXT("is cars 9"), TEXT("wait 2"), TEXT("shot 5-again"),
		TEXT("until menu 1"), TEXT("until page LOBBY"), TEXT("is in 1"), TEXT("wait 1"), TEXT("is playing 0"), TEXT("shot 6-back"),
		TEXT("until online 0"), TEXT("wait 0.5"), TEXT("is page TOGETHER"), TEXT("shot 7-host-left"),
	};
	// A guest with mods, and a host without.
	const TCHAR* const HostModsScript[] = {
		TEXT("wait 7"), TEXT("to Play together"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("to Host a game"), TEXT("key Enter"), TEXT("is page LOBBY"), TEXT("until people 2"), TEXT("until theircar Tiny"), TEXT("wait 1"), TEXT("shot 1-lobby"), TEXT("to Body shop"), TEXT("key Enter"), TEXT("is page BODY SHOP"), TEXT("to Paint job"), TEXT("key Right"), TEXT("to Roof"), TEXT("key Right"), TEXT("is bolted 1"), TEXT("until theircar Monster"), TEXT("key Escape"), TEXT("is page LOBBY"), TEXT("wait 0.5"), TEXT("shot 2-monster"), TEXT("to Others"), TEXT("key Left"), TEXT("is bots 6"), TEXT("to Start"), TEXT("key Enter"),
		TEXT("wait 1"), TEXT("until menu 0"), TEXT("until held 0"), TEXT("is cars 8"), TEXT("is theircar Monster"), TEXT("is theirjob Ninety-nine"), TEXT("is theirgear 1"), TEXT("is theirnumber 6"), TEXT("is wears 0"), TEXT("is bolted 1"), TEXT("wait 6"), TEXT("shot 3-playing"), TEXT("until people 1"), TEXT("wait 2"),
	};
	const TCHAR* const GuestModsScript[] = {
		TEXT("wait 7"), TEXT("to Mods"), TEXT("key Enter"), TEXT("to Add an example"), TEXT("key Enter"), TEXT("is mods 1"), TEXT("oddmods"), TEXT("to Look again"), TEXT("key Enter"), TEXT("is mods 4"), TEXT("is modcars 6"), TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("to Car"), TEXT("key Left"), TEXT("is modcar odd/tiny"), TEXT("to Body shop"), TEXT("key Enter"), TEXT("to Paint job"), TEXT("key Left"), TEXT("is worn example-mod/ninety-nine"), TEXT("to Number"), TEXT("key Left"), TEXT("is number 6"), TEXT("to Roof"), TEXT("key Left"), TEXT("is gear0 example-mod/last-cone"), TEXT("key Escape"),
		TEXT("to Play together"), TEXT("key Enter"), TEXT("is page TOGETHER"), TEXT("until found 1"), TEXT("wait 0.3"), TEXT("key Up"), TEXT("key Up"), TEXT("key Enter"), TEXT("is page LOBBY"), TEXT("until in 1"), TEXT("until theirjob Twin stripes"), TEXT("wait 0.5"), TEXT("shot 1-lobby"), TEXT("to Car"), TEXT("key Left"), TEXT("is modcar odd/plain"), TEXT("key Left"), TEXT("is modcar odd/monster"),
		TEXT("until menu 0"), TEXT("wait 1"), TEXT("until held 0"), TEXT("is cars 8"), TEXT("is odd 1"), TEXT("is wears 10"), TEXT("is bolted 1"), TEXT("is theirjob Twin stripes"), TEXT("is theirgear 1"), TEXT("is theirnumber 7"), TEXT("wait 6"), TEXT("shot 2-playing"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("to Leave"), TEXT("key Enter"), TEXT("wait 1"), TEXT("until menu 1"), TEXT("until page DEMO HILL"), TEXT("wait 2"), TEXT("is online 0"),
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
	const TCHAR* const ModsScript[] = {
		TEXT("wait 7"), TEXT("is page DEMO HILL"), TEXT("is mods 0"), TEXT("to Mods"), TEXT("wait 0.3"), TEXT("shot 01-main"), TEXT("key Enter"), TEXT("is page MODS"), TEXT("wait 0.3"), TEXT("shot 01-none"),
		TEXT("to Add an example"), TEXT("key Enter"), TEXT("is mods 1"), TEXT("is page MODS"), TEXT("is modtroubles 0"), TEXT("is modcars 1"), TEXT("is jobs 11"), TEXT("wait 0.3"), TEXT("shot 02-example"),
		TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("to Car"), TEXT("is car 0"), TEXT("key Left"), TEXT("is modcar example-mod/whippy"), TEXT("is odd 1"), TEXT("wait 1.5"), TEXT("shot 02-whippy"),
		TEXT("to Body shop"), TEXT("key Enter"), TEXT("is page BODY SHOP"), TEXT("to Paint job"), TEXT("key Left"), TEXT("is worn example-mod/ninety-nine"), TEXT("wait 1.2"), TEXT("shot 02-ninety-nine"), TEXT("to Number"), TEXT("is number 7"), TEXT("key Left"), TEXT("key Left"), TEXT("is number 5"), TEXT("wait 1.2"), TEXT("shot 02-five"),
		TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("to Car"), TEXT("key Right"), TEXT("is car 0"), TEXT("is odd 0"), TEXT("to Body shop"), TEXT("key Enter"), TEXT("to Paint job"), TEXT("key Right"), TEXT("is job -1"), TEXT("wait 1"), TEXT("shot 03-none"),
		TEXT("key Right"), TEXT("is job 0"), TEXT("wait 1.2"), TEXT("shot 03-twin"),
		TEXT("key Right"), TEXT("is job 1"), TEXT("wait 1.2"), TEXT("shot 03-hotrod"),
		TEXT("key Right"), TEXT("is job 2"), TEXT("wait 1.2"), TEXT("shot 03-bignumber"),
		TEXT("key Right"), TEXT("is job 3"), TEXT("wait 1.2"), TEXT("shot 03-cab"),
		TEXT("key Right"), TEXT("is job 4"), TEXT("wait 1.2"), TEXT("shot 03-tiger"),
		TEXT("key Right"), TEXT("is job 5"), TEXT("wait 1.2"), TEXT("shot 03-camo"),
		TEXT("key Right"), TEXT("is job 6"), TEXT("wait 1.2"), TEXT("shot 03-candy"),
		TEXT("key Right"), TEXT("is job 7"), TEXT("wait 1.2"), TEXT("shot 03-dots"),
		TEXT("key Right"), TEXT("is job 8"), TEXT("wait 1.2"), TEXT("shot 03-hauling"),
		TEXT("key Right"), TEXT("is job 9"), TEXT("wait 1.2"), TEXT("shot 03-sunset"),
		// and something bolted on everywhere
		TEXT("is bolted 0"), TEXT("to Roof"), TEXT("key Left"), TEXT("is gear0 example-mod/last-cone"), TEXT("wait 1.2"), TEXT("shot 03-cone"), TEXT("key Left"), TEXT("is gear0 shark-fin"), TEXT("key Left"), TEXT("is gear0 number-board"), TEXT("wait 0.5"), TEXT("shot 03-board"), TEXT("key Right"), TEXT("key Right"),
		TEXT("to Hood"), TEXT("key Right"), TEXT("is gear1 scoop"), TEXT("to Trunk"), TEXT("key Right"), TEXT("is gear2 ironing-board"), TEXT("to Front"), TEXT("key Left"), TEXT("is gear3 moustache"), TEXT("to Rear"), TEXT("key Right"), TEXT("is gear4 wide-load"), TEXT("to Sides"), TEXT("key Right"), TEXT("is gear5 oars"), TEXT("is bolted 6"),
		TEXT("wait 1.5"), TEXT("shot 03-bolted"), TEXT("to Hood"), TEXT("key Left"), TEXT("is bolted 5"), TEXT("to Paint job"),
		// other bodies, and what's no good
		TEXT("oddmods"), TEXT("key Escape"), TEXT("to Mods"), TEXT("key Enter"), TEXT("is page MODS"), TEXT("is mods 4"), TEXT("is modcars 6"), TEXT("is jobs 12"), TEXT("is modtroubles 5"), TEXT("wait 0.3"), TEXT("shot 04-odd"),
		TEXT("key Escape"), TEXT("to Car"), TEXT("key Left"), TEXT("is modcar odd/tiny"), TEXT("wait 1.5"), TEXT("shot 05-tiny"), TEXT("key Left"), TEXT("is modcar odd/plain"), TEXT("key Left"), TEXT("is modcar odd/monster"), TEXT("wait 1.5"), TEXT("shot 05-monster"),
		TEXT("key Left"), TEXT("is modcar odd/long"), TEXT("wait 1.5"), TEXT("shot 05-long"), TEXT("key Left"), TEXT("is modcar odd/bus"), TEXT("wait 1.5"), TEXT("shot 05-bus"), TEXT("key Left"), TEXT("is modcar example-mod/whippy"),
		// a race in it; then it's switched off, and there again once it's on
		TEXT("to Start"), TEXT("key Enter"), TEXT("wait 1"), TEXT("until menu 0"), TEXT("until held 0"), TEXT("is odd 1"), TEXT("is wears 9"), TEXT("is bolted 5"), TEXT("wait 3"), TEXT("shot 06-racing"), TEXT("key Escape"), TEXT("wait 0.3"), TEXT("to Main menu"), TEXT("key Enter"), TEXT("wait 1"), TEXT("until menu 1"), TEXT("until page DEMO HILL"), TEXT("wait 3"),
		TEXT("is modcar example-mod/whippy"), TEXT("reload"), TEXT("is modcar example-mod/whippy"), TEXT("is number 5"),
		TEXT("to Mods"), TEXT("key Enter"), TEXT("to Example mod"), TEXT("key Right"), TEXT("is modcars 5"), TEXT("is jobs 11"), TEXT("is odd 0"), TEXT("is bolted 4"), TEXT("is modcar example-mod/whippy"), TEXT("wait 1.5"), TEXT("shot 07-off"), TEXT("reload"), TEXT("is odd 0"), TEXT("to Example mod"), TEXT("key Right"), TEXT("is odd 1"), TEXT("is bolted 5"), TEXT("is modcars 6"),
		TEXT("key Escape"), TEXT("is page DEMO HILL"),
	};
	// With -updates=0.2.0: what there is in either channel, and a download all the way to the installer. With whatever GitHub
	// has, so it needs the internet, and takes 0.6 GB from there.
	const TCHAR* const UpdatesScript[] = {
		TEXT("until page DEMO HILL"), TEXT("until update known"), TEXT("to Updates"), TEXT("wait 0.3"), TEXT("shot 01-main"), TEXT("key Enter"), TEXT("is page UPDATES"), TEXT("is row 0"), TEXT("is newer "), TEXT("wait 0.3"), TEXT("shot 02-release"),
		TEXT("key Right"), TEXT("is update known"), TEXT("is newer 0.3.0"), TEXT("wait 0.3"), TEXT("shot 03-beta"), TEXT("key Right"), TEXT("is newer "), TEXT("key Right"), TEXT("is newer 0.3.0"), TEXT("key Escape"), TEXT("is page DEMO HILL"), TEXT("wait 0.3"), TEXT("shot 04-news"),
		TEXT("to Updates"), TEXT("key Enter"), TEXT("to Download 0.3.0"), TEXT("key Enter"), TEXT("is update loading"), TEXT("wait 2"), TEXT("shot 05-loading"), TEXT("key Up"), TEXT("is row 0"), TEXT("key Right"), TEXT("is update loading"), TEXT("is newer 0.3.0"), TEXT("key Escape"), TEXT("is page DEMO HILL"),
		TEXT("until update ready"), TEXT("to Updates"), TEXT("key Enter"), TEXT("wait 0.3"), TEXT("shot 06-ready"), TEXT("to Install 0.3.0"), TEXT("key Enter"), TEXT("is update handed"), TEXT("wait 0.3"), TEXT("shot 07-handed"),
	};
	// The same with -badsum: it isn't what was published.
	const TCHAR* const BadUpdateScript[] = {
		TEXT("until page DEMO HILL"), TEXT("until update known"), TEXT("to Updates"), TEXT("key Enter"), TEXT("key Right"), TEXT("to Download 0.3.0"), TEXT("key Enter"), TEXT("is update loading"), TEXT("until update failed"), TEXT("is page UPDATES"), TEXT("wait 0.3"), TEXT("shot 01-refused"),
	};
	constexpr double MostPatience = 90.0;  // s
	TArrayView<const TCHAR* const> Chosen()
	{
		FString Which;
		FParse::Value(FCommandLine::Get(), TEXT("-menutest="), Which);
		return Which == TEXT("host") ? TArrayView<const TCHAR* const>(HostScript) : Which == TEXT("guest") ? TArrayView<const TCHAR* const>(GuestScript) : Which == TEXT("hostmods") ? TArrayView<const TCHAR* const>(HostModsScript) : Which == TEXT("guestmods") ? TArrayView<const TCHAR* const>(GuestModsScript) : Which == TEXT("mods") ? TArrayView<const TCHAR* const>(ModsScript) : Which == TEXT("deck") ? TArrayView<const TCHAR* const>(DeckScript) : Which == TEXT("code") ? TArrayView<const TCHAR* const>(CodeScript) : Which == TEXT("drive") ? TArrayView<const TCHAR* const>(DriveScript) : Which == TEXT("career") ? TArrayView<const TCHAR* const>(CareerScript) : Which == TEXT("editor") ? TArrayView<const TCHAR* const>(EditorScript) : Which == TEXT("updates") ? TArrayView<const TCHAR* const>(UpdatesScript) : Which == TEXT("badupdate") ? TArrayView<const TCHAR* const>(BadUpdateScript) : Which == TEXT("people") ? TArrayView<const TCHAR* const>(PeopleScript) : TArrayView<const TCHAR* const>(Script);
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

/** How many mounts have something on them. */
// The real mouse stays out of it, or a test goes wrong whenever somebody's at the computer.
class FDHOwnMouse : public IInputProcessor
{
public:
	bool bTest = false;  // it's the test that is at it

	virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
	virtual bool HandleMouseMoveEvent(FSlateApplication&, const FPointerEvent&) override { return !bTest; }
	virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent&) override { return !bTest; }
	virtual bool HandleMouseButtonUpEvent(FSlateApplication&, const FPointerEvent&) override { return !bTest; }
	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication&, const FPointerEvent&) override { return !bTest; }
	virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication&, const FPointerEvent&, const FPointerEvent*) override { return !bTest; }
};

static int64 CountOn(const dh::port::GearSet& Set) { return std::count_if(Set.begin(), Set.end(), [](int Each) { return Each >= 0; }); }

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
	if (Of == TEXT("drawn"))
	{
		return It.Drawn;
	}
	if (Of == TEXT("looking"))
	{
		return LookingAt;
	}
	if (Of == TEXT("modcar") || Of == TEXT("worn"))
	{
		return Of == TEXT("modcar") ? It.ModCar : It.PaintJob;
	}
	if (Of.StartsWith(TEXT("their")))
	{
		// The first of the other players: in the lobby as it comes in, on the track as it is there.
		dh::port::Outfit Seen;
		int32 Style = INDEX_NONE;
		if (Online() && FramesToLoad == 0)
		{
			for (int32 i = 0; i < Cars.Num() && Style < 0; ++i)
			{
				if (IsPlayer(i) && i != Field->Me)
				{
					Style = Cars[i]->Style();
					Seen = dh::port::outfit_of(Style, Cars[i]->PaintJob(), Cars[i]->Bolted, Net().Round->cars[i].outfit.number);
				}
			}
		}
		else if (Net().Hosting() || Net().Visiting())
		{
			const int32 Me = Net().Hosting() ? 0 : Net().Visiting()->id();
			for (const dh::port::Player& Each : Net().Hosting() ? Net().Hosting()->players() : Net().Visiting()->players())
			{
				if (Each.id != Me && Style < 0)
				{
					Seen = Each.look.outfit;
					Style = dh::port::style_in(Seen, Each.look.style);
				}
			}
		}
		const dh::port::PaintJob* Job = dh::port::paint_job(dh::port::job_in(Seen));
		return Of == TEXT("theircar") ? (Style < 0 ? FString() : FString(UTF8_TO_TCHAR(dh::port::car_setup(static_cast<dh::port::BodyStyle>(Style)).name)))
			: Of == TEXT("theirjob") ? (Job ? FString(UTF8_TO_TCHAR(Job->name.c_str())) : FString())
			: FString::FromInt(Of == TEXT("theirgear") ? int32(CountOn(dh::port::gear_in(Seen))) : Seen.number);
	}
	if (Of.StartsWith(TEXT("gear")) && Of.Len() == 5)  // without a number it's the gearbox's
	{
		const int32 Which = FCString::Atoi(*Of.Mid(4));
		return It.Gear.IsValidIndex(Which) ? It.Gear[Which] : FString();
	}
	const auto InMods = [](TFunctionRef<int32(const DHMods::FMod&)> Each) {
		int32 All = 0;
		for (const DHMods::FMod& Mod : DHMods::All())
		{
			All += Each(Mod);
		}
		return All;
	};
	const dh::port::OwnTrack Track = Session->Drawing ? Session->Drawing->It.track() : DHTracks::Find(LookingAt) ? DHTracks::Find(LookingAt)->Track : dh::port::OwnTrack();
	if (Of == TEXT("update"))
	{
		return Session->Updates->Name();
	}
	if (Of == TEXT("newer"))
	{
		return Session->Updates->Newer();
	}
	if (Of == TEXT("trackname"))
	{
		return DHTracks::Name(Track);
	}
	if (Of == TEXT("corner0"))
	{
		return Track.any() ? FString::Printf(TEXT("%d,%d"), Track.corners[0].x, Track.corners[0].z) : FString(TEXT("-"));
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
	if (Of == TEXT("thing0") || Of == TEXT("thing1"))
	{
		const size_t Which = Of == TEXT("thing0") ? 0 : 1;
		return Which < Track.props.size() ? FString::Printf(TEXT("%d,%d"), Track.props[Which].x, Track.props[Which].z) : FString(TEXT("-"));
	}
	const dh::port::GuestSession* const Guest = Net().Visiting();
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
		: Of == TEXT("odd") ? int32(Session->bInMenu ? It.Style() >= int32(dh::port::BodyStyle::Count) : Car->Style() >= int32(dh::port::BodyStyle::Count))
		: Of == TEXT("job") ? It.Job()
		: Of == TEXT("wears") ? Car->PaintJob()
		: Of == TEXT("bolted") ? int32(CountOn(Session->bInMenu ? It.Bolted() : Car->Bolted))
		: Of == TEXT("number") ? It.Number
		: Of == TEXT("mods") ? DHMods::All().Num()
		: Of == TEXT("modcars") ? DHMods::Cars().Num()
		: Of == TEXT("jobs") ? DHMods::PaintJobs().Num()
		: Of == TEXT("modtroubles") ? InMods([](const DHMods::FMod& Mod) { return Mod.Troubles.Num(); })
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
		: Of == TEXT("help") ? Settings->DrivingHelp
		: Of == TEXT("gear") ? Cars[0]->Status().Gear
		: Of == TEXT("way") ? (Cars[0]->Status().Speed > 3.5) - (Cars[0]->Status().Speed < -3.5)
		: Of == TEXT("waits") ? Cars[0]->Status().bGearWaits
		: Of == TEXT("refused") ? Cars[0]->Status().Refused
		: Of == TEXT("ignored") ? Cars[0]->Status().ShiftsIgnored
		: Of == TEXT("listening") ? Menu && Menu->Listening()
		: Of == TEXT("money") ? Session->Career().money
		: Of == TEXT("owned") ? int32(Session->Career().cars.size())
		: Of == TEXT("offers") ? int32(Session->Career().lot.size())
		: Of == TEXT("events") ? int32(Session->Career().events.size())
		: Of == TEXT("played") ? Session->Career().played
		: Of == TEXT("career") ? InCareer()
		: Of == TEXT("mine") ? InCareer() && Session->Career().car() && Cars[0]->Style() == int32(Session->Career().car()->style) && Cars[0]->Bodywork().State().all_health() == Session->Career().car()->wear.health
		: Of == TEXT("settled") ? Settled()
		: Of == TEXT("corners") ? int32(Track.corners.size())
		: Of == TEXT("things") ? int32(Track.props.size())
		: Of == TEXT("tool") ? (Session->Drawing ? Session->Drawing->Tool : -99)
		: Of == TEXT("pickedthing") ? (Session->Drawing ? Session->Drawing->PickedThing : -99)
		: Of == TEXT("offered") ? Guest && Guest->plan().own.any() && !DHTracks::All().ContainsByPredicate([Guest](const DHTracks::FEntry& Each) { return Each.Track.same(Guest->plan().own); })
		: Of == TEXT("radius0") ? (Track.any() ? Track.corners[0].radius : -1)
		: Of == TEXT("width") ? Track.width
		: Of == TEXT("banking") ? Track.banking
		: Of == TEXT("scenery") ? Track.scenery
		: Of == TEXT("good") ? Session->Drawing && Session->Drawing->It.look().good()
		: Of == TEXT("changed") ? Session->Drawing && Session->Drawing->Changed()
		: Of == TEXT("picked") ? (Session->Drawing ? Session->Drawing->Picked : -99)
		: Of == TEXT("holding") ? Board && Board->Holding()
		: Of == TEXT("onmap") ? Board && Board->HasAnyUserFocus()
		: Of == TEXT("tracks") ? DHTracks::All().Num()
		: Of == TEXT("trying") ? Trying()
		: Of == TEXT("made") ? bOnDrawn
		: Of == TEXT("held") ? Cars[0]->Status().HeldFor > 0.0
		: -99;
	return FString::FromInt(Value);
}

void ADHGameMode::RunMenuTest()
{
	static TSharedPtr<FDHOwnMouse> Filter;
	if (!Filter)
	{
		Filter = MakeShared<FDHOwnMouse>();
		FSlateApplication::Get().RegisterInputPreProcessor(Filter, 0);
	}
	const TGuardValue<bool> Ours(Filter->bTest, true);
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
	else if (What == TEXT("to") && Menu)
	{
		// Down to the row of that name.
		if (Menu->RowName() != Rest && Hovering++ < Menu->Rows())
		{
			Held = EKeys::Down;
			FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(Held, FModifierKeysState(), 0, false, 0, 0));
			--Session->TestStep;
			return;
		}
		Hovering = 0;
		if (Menu->RowName() != Rest)
		{
			++Wrong;
			Session->TestReport += FString::Printf(TEXT("step %d: no row %s\n"), Session->TestStep, *Rest);
		}
	}
	else if (What == TEXT("onetrack"))
	{
		dh::port::OwnTrack Track = dh::port::OwnTrack::examples()[1];
		Track.name = "Host track";
		FString Key;
		DHTracks::Save(Track, Key);
	}
	else if (What == TEXT("oddmods"))
	{
		// As far from ours as they may be, one thing by itself, and what can't be read.
		const TPair<const TCHAR*, const TCHAR*> Files[] = {
			{TEXT("odd/mod.json"), TEXT("{\"name\": \"Odd ones\", \"author\": \"Nobody\"}")},
			{TEXT("odd/cars/tiny.json"), TEXT("{\"name\": \"Tiny\", \"base\": \"hatch\", \"size\": {\"length\": 3.0, \"width\": 1.5, \"wheelbase\": 1.9, \"track\": 1.25, \"wheel_radius\": 0.26}, \"drive\": {\"mass\": 520, \"power\": 0.4, \"brakes\": 0.35, \"tires\": 14}}")},
			{TEXT("odd/cars/monster.json"), TEXT("{\"name\": \"Monster\", \"base\": \"suv\", \"size\": {\"wheel_radius\": 0.75, \"wheel_width\": 0.6, \"track\": 2.5, \"lift\": 0.35}, \"drive\": {\"mass\": 3600, \"power\": 3.5, \"brakes\": 2.5, \"body\": 1.4, \"firm\": 0.8, \"lean\": 3.0, \"slip\": 0.5}}")},
			{TEXT("odd/cars/bus.json"), TEXT("{\"name\": \"Bus\", \"base\": \"van\", \"size\": {\"length\": 10.5, \"width\": 2.4, \"wheelbase\": 5.6, \"wheel_radius\": 0.48, \"lift\": 0.1}, \"shape\": {\"cabin\": {\"height\": 1.5}}, \"drive\": {\"mass\": 7500, \"power\": 3.2, \"brakes\": 4.0, \"body\": 1.6, \"lean\": 2.5, \"height\": 0.35}}")},
			{TEXT("odd/cars/long.json"), TEXT("{\"name\": \"Long one\", \"base\": \"wagon\", \"engine\": \"straight_six\", \"size\": {\"length\": 5.9, \"wheelbase\": 3.3}, \"shape\": {\"cabin\": {\"height\": 0.68}}, \"drive\": {\"mass\": 2450, \"power\": 1.05, \"body\": 1.2}}")},
			{TEXT("odd/cars/plain.json"), TEXT("{\"name\": \"Plain\", \"base\": \"coupe\"}")},
			{TEXT("alone.json"), TEXT("{\"name\": \"By itself\", \"parts\": [{\"is\": \"disc\", \"at\": [2.7, 1.0], \"radius\": 0.3, \"color\": \"red\"}]}")},
			{TEXT("broken/mod.json"), TEXT("{\"name\": ")},
			{TEXT("broken/cars/a.json"), TEXT("not json")},
			{TEXT("broken/cars/b.json"), TEXT("{\"name\": \"B\", \"wings\": 2}")},
			{TEXT("broken/paint/c.json"), TEXT("{\"name\": \"C\"}")},
			{TEXT("broken/tracks/d.json"), TEXT("{\"name\": \"D\"}")}};
		for (const auto& [Name, Text] : Files)
		{
			FFileHelper::SaveStringToFile(FString(Text), *(DHMods::Folder() / Name));
		}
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
	else if (What == TEXT("ctrl"))
	{
		const FModifierKeysState Ctrl(false, false, true, false, false, false, false, false, false);
		FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(FKey(*Rest), Ctrl, 0, false, 0, 0));
		FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(FKey(*Rest), Ctrl, 0, false, 0, 0));
		Until = Now + 0.1;
	}
	else if (What == TEXT("stick"))
	{
		FString Axis, Value;
		Rest.Split(TEXT(" "), &Axis, &Value);
		FSlateApplication::Get().ProcessAnalogInputEvent(FAnalogInputEvent(FKey(*Axis), FModifierKeysState(), 0, false, 0, 0, FCString::Atof(*Value)));
	}
	else if ((What == TEXT("press") || What == TEXT("drag") || What == TEXT("drop") || What == TEXT("right") || What == TEXT("point") || What == TEXT("wheel")) && Board && Session->Drawing)
	{
		// The mouse on the map: at so many metres, at a corner or at the start line.
		const dh::port::TrackDrawing& On = Session->Drawing->It;
		static FVector2D Mouse;
		const FVector2D Was = Mouse;
		FString X, Z;
		if (Rest == TEXT("line"))
		{
			Mouse = Board->Spot(On.look().line_at.x, On.look().line_at.z);
		}
		else if (Rest.Split(TEXT(" "), &X, &Z))
		{
			const dh::port::OwnTrack::Corner Corner = X == TEXT("corner") && FCString::Atoi(*Z) < int32(On.track().corners.size()) ? On.track().corners[FCString::Atoi(*Z)] : dh::port::OwnTrack::Corner();
			const dh::port::OwnTrack::Prop Thing = X == TEXT("thing") && FCString::Atoi(*Z) < int32(On.track().props.size()) ? On.track().props[FCString::Atoi(*Z)] : dh::port::OwnTrack::Prop();
			Mouse = X == TEXT("corner") ? Board->Spot(Corner.x, Corner.z) : X == TEXT("thing") ? Board->Spot(Thing.x, Thing.z) : Board->Spot(FCString::Atod(*X), FCString::Atod(*Z));
		}
		FSlateApplication& Slate = FSlateApplication::Get();
		const FKey Button = What == TEXT("right") ? EKeys::RightMouseButton : EKeys::LeftMouseButton;
		const bool bDown = What == TEXT("drag") || What == TEXT("drop");
		if (What != TEXT("wheel"))
		{
			Slate.ProcessMouseMoveEvent(FPointerEvent(0, 0, Mouse, Was, bDown ? TSet<FKey>{Button} : TSet<FKey>(), FKey(), 0.0f, FModifierKeysState()));
		}
		else
		{
			Slate.ProcessMouseWheelOrGestureEvent(FPointerEvent(0, 0, Mouse, Mouse, TSet<FKey>(), EKeys::Invalid, FCString::Atof(*Rest), FModifierKeysState()), nullptr);
		}
		if (What == TEXT("press") || What == TEXT("right"))
		{
			Slate.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(0, 0, Mouse, Mouse, TSet<FKey>{Button}, Button, 0.0f, FModifierKeysState()));
		}
		if (What == TEXT("drop") || What == TEXT("right"))
		{
			Slate.ProcessMouseButtonUpEvent(FPointerEvent(0, 0, Mouse, Mouse, TSet<FKey>(), Button, 0.0f, FModifierKeysState()));
		}
		Until = Now + 0.12;
	}
	else if (What == TEXT("draft") && Session->Drawing)
	{
		// As it would be found by the next game.
		dh::port::OwnTrack Track;
		FString Key;
		const bool bThere = DHTracks::Draft(Track, Key);
		if (!bThere || !Track.same(Session->Drawing->It.track()) || Key != Session->Drawing->Key)
		{
			++Wrong;
			Session->TestReport += FString::Printf(TEXT("step %d: the draft: there %d, the same %d, of %s\n"), Session->TestStep, bThere, Track.same(Session->Drawing->It.track()), *Key);
		}
	}
	else if (What == TEXT("trackfiles"))
	{
		// Read again it's the same. A second of that name gets a file of its own; one of the other game's opens, and what's
		// broken is left out, whatever it is.
		const dh::port::OwnTrack Was = DHTracks::Find(LookingAt)->Track;
		DHTracks::Look();
		const DHTracks::FEntry* Again = DHTracks::Find(LookingAt);
		const bool bSame = Again && Again->Track.same(Was);
		FString Key;
		const bool bSecond = DHTracks::Save(Was, Key).IsEmpty() && Key == LookingAt + TEXT(" 2");
		const TCHAR* const Files[] = {
			TEXT("{\"name\":\"Theirs\",\"about\":\"x\",\"width\":17,\"banking\":12,\"stand\":2,\"groove\":-2.5,\"comment\":\"Hello [things boulder 200 20 90, dragon 1 2 3, barn 5] there\",\"props\":[[\"tree\",1,2],{\"is\":\"tree\",\"at\":[200,10],\"turn\":-30.4},{\"is\":\"dragon\",\"at\":[1,2]},{\"is\":\"hay\",\"at\":[900,0]},{\"is\":\"hay\",\"at\":\"x\"}],\"corners\":[[-120,-120,40],[-120,120,40],[120,120,40],[120,-120,40]]}"),
			TEXT("{\"name\":\"Broken\",\"corners\":[[1,2],[3,4,5],[6,7,8]]}"), TEXT("{\"name\":7,\"corners\":\"no\"}"), TEXT("[1,2,3]"), TEXT("{\"corners\":[[1e300,0,1],[0,-1e300,-5],[null,3,4]]}"), TEXT("not json"), TEXT("")};
		for (int32 i = 0; i < UE_ARRAY_COUNT(Files); ++i)
		{
			FFileHelper::SaveStringToFile(FString(Files[i]), *(DHTracks::Folder() / FString::Printf(TEXT("odd%d.json"), i)));
		}
		DHTracks::Look();
		const int32 Now_ = DHTracks::All().Num();
		const DHTracks::FEntry* Theirs = DHTracks::Find(TEXT("odd0"));
		const bool bTheirs = Theirs && Theirs->Trouble.IsEmpty() && Theirs->Track.width == 17 && Theirs->Track.banking == 10 && Theirs->Track.corners.size() == 4 &&
			Theirs->Track.props == std::vector<dh::port::OwnTrack::Prop>{{int(dh::port::PropIs::Tree), 200, 10, 330}, {int(dh::port::PropIs::Boulder), 200, 20, 90}};
		// What we don't know in it is still there when we've changed it.
		FString TheirKey = TEXT("odd0"), Text;
		dh::port::OwnTrack Changed = Theirs ? Theirs->Track : Was;
		Changed.scenery = 1;
		DHTracks::Save(Changed, TheirKey);
		FFileHelper::LoadFileToString(Text, *(DHTracks::Folder() / TEXT("odd0.json")));
		const bool bStill = Text.Contains(TEXT("props")) && Text.Contains(TEXT("\"dragon\"")) && Text.Contains(TEXT("Hello")) && Text.Contains(TEXT("there")) && Text.Contains(TEXT("boulder 200 20 90")) && !Text.Contains(TEXT("barn")) && Text.Contains(TEXT("groove")) && !Text.Contains(TEXT("stand")) && DHTracks::Find(TEXT("odd0")) && DHTracks::Find(TEXT("odd0"))->Track == Changed;
		// As many things as there can be still make a file that the other game would read, and we do.
		dh::port::OwnTrack Full = Was;
		Full.props.clear();
		for (int32 i = 0; i < dh::port::OwnTrack::kMostProps; ++i)
		{
			Full.props.push_back({i % int32(dh::port::PropIs::Count), -290 + i % 100, -290 + i % 7, 345 - i % 100});
		}
		FString FullKey;
		DHTracks::Save(Full, FullKey);
		FFileHelper::LoadFileToString(Text, *(DHTracks::Folder() / (FullKey + TEXT(".json"))));
		DHTracks::Look();
		const DHTracks::FEntry* Read = DHTracks::Find(FullKey);
		if (!Read || !Read->Track.same(Full) || Text.Len() > 32768)
		{
			++Wrong;
			Session->TestReport += FString::Printf(TEXT("step %d: files: with %d things %d letters, there %d\n"), Session->TestStep, int32(Full.props.size()), Text.Len(), Read != nullptr);
		}
		DHTracks::Delete(FullKey);
		DHTracks::Delete(TEXT("odd0"));
		DHTracks::Delete(Key);
		if (!bSame || !bSecond || Now_ != 6 || !bTheirs || !bStill || DHTracks::All().Num() != 4)
		{
			++Wrong;
			Session->TestReport += FString::Printf(TEXT("step %d: files: same %d, second %d (%s), %d there, theirs %d, kept %d, %d left\n"), Session->TestStep, bSame, bSecond, *Key, Now_, bTheirs, bStill, DHTracks::All().Num());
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
