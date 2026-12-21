// aa_types.h - pure Android Auto data types shared between session.h and
// ctrl.h (no mbedTLS dependency so host tests stay lightweight).
#ifndef ANDROID_AUTO_AA_TYPES_H
#define ANDROID_AUTO_AA_TYPES_H

#include "types.h"

#include <string>

namespace aa {

// Our channel numbers, as advertised in the service discovery response.
constexpr u8 kChControl = 0;
constexpr u8 kChInput = 1;
constexpr u8 kChSensor = 2;
constexpr u8 kChVideo = 3;
constexpr u8 kChMediaAudio = 4;
constexpr u8 kChGuidanceAudio = 5;
constexpr u8 kChSystemAudio = 6;
constexpr u8 kChMic = 7;           // advertised always: the phone ends the session without one
constexpr u8 kChNavigation = 9;
constexpr u8 kChMediaStatus = 10;

// AA keycodes (KeyCode.proto + Audi car keys from mmi3g-endgame).
enum Key : u32 {
	kKeyMenu = 0x02,
	kKeyHome = 0x03,
	kKeyBack = 0x04,
	kKeyPhone = 0x05,
	kKeyCallEnd = 0x06,
	kKeyUp = 0x13,
	kKeyDown = 0x14,
	kKeyLeft = 0x15,
	kKeyRight = 0x16,
	kKeyEnter = 0x17,
	kKeyMic = 0x54,
	kKeyTogglePlay = 0x55,
	kKeyNext = 0x57,
	kKeyPrev = 0x58,
	kKeyPlay = 0x7e,
	kKeyPause = 0x7f,
	kKeyRotary = 65536,
	kKeyMedia = 65537,
	kKeyNav = 65538,
	kKeyRadio = 65539,
	kKeyTel = 65540,
};

// AA gear sensor values (SensorData.proto Gear).
constexpr u32 kGearDrive = 100;
constexpr u32 kGearPark = 101;
constexpr u32 kGearReverse = 102;

// NavEvent::has bitmask.
constexpr u32 kNavStatus = 1u << 0;
constexpr u32 kNavTurn = 1u << 1;
constexpr u32 kNavDist = 1u << 2;
constexpr u32 kNavDest = 1u << 3;
constexpr u32 kNavRoad = 1u << 4;

// Nav status values (NavigationStatusService.proto).
constexpr i32 kNavUnavailable = 0;
constexpr i32 kNavActive = 1;
constexpr i32 kNavInactive = 2;
constexpr i32 kNavRerouting = 3;

// Navigation maneuver enum (AA 1.6 NavigationTurnEvent / NavigationState).
enum Maneuver : i32 {
	kManUnknown = 0,
	kManDepart = 1,
	kManNameChange = 2,
	kManKeepLeft = 3,
	kManKeepRight = 4,
	kManSlightLeft = 5,
	kManSlightRight = 6,
	kManLeft = 7,
	kManRight = 8,
	kManSharpLeft = 9,
	kManSharpRight = 10,
	kManUTurnLeft = 11,
	kManUTurnRight = 12,
	kManOnRampSlightLeft = 13,
	kManOnRampSlightRight = 14,
	kManOnRampLeft = 15,
	kManOnRampRight = 16,
	kManOnRampSharpLeft = 17,
	kManOnRampSharpRight = 18,
	kManOnRampUTurnLeft = 19,
	kManOnRampUTurnRight = 20,
	kManOffRampSlightLeft = 21,
	kManOffRampSlightRight = 22,
	kManOffRampLeft = 23,
	kManOffRampRight = 24,
	kManForkLeft = 25,
	kManForkRight = 26,
	kManMergeLeft = 27,
	kManMergeRight = 28,
	kManMerge = 29,
	kManRoundaboutEnter = 30,
	kManRoundaboutExit = 31,
	kManRoundaboutCw = 32,
	kManRoundaboutCwAngle = 33,
	kManRoundaboutCcw = 34,
	kManRoundaboutCcwAngle = 35,
	kManStraight = 36,
	kManFerryBoat = 37,
	kManFerryTrain = 38,
	kManDestination = 39,
	kManDestinationStraight = 40,
	kManDestinationLeft = 41,
	kManDestinationRight = 42,
};

struct NavEvent {
	u32 has = 0;
	i32 status = 0;
	i32 maneuver = 0;
	i32 exit = 0;
	i32 angle = 0;
	i32 dist_m = 0;
	i32 dist_s = 0;
	i32 dest_m = 0;
	i32 dest_s = 0;
	std::string road;
	std::string cur_road;
};

struct MediaStatus {
	i32 state = 0;
	i32 pos_s = 0;
	i32 shuffle = 0;
	i32 repeat = 0;
	i32 rating = 0;
	std::string source;
};

struct MediaMeta {
	i32 duration_s = 0;
	std::string song;
	std::string artist;
	std::string album;
	std::string playlist;
};

} // namespace aa

#endif
