#pragma once

#include "pipo/config.hpp"

#include <cstddef>
#include <cstdint>

// Every hardware version this firmware can drive.
//
// One firmware image runs on all of them. Each device stores which board it
// is (NVS key "board") on its first boot and keeps it across OTA updates, so
// an update never re-guesses the wiring. Pin numbers mean different things on
// different boards (GPIO1 is the power rail on v0 but the battery divider on
// v1), so a wrong guess could drive a pin against another part.
//
// Adding a board: give it the next id (never reuse or renumber one), add a
// profile in boards.cpp, and keep old profiles so devices in the field still
// find theirs after an update.

namespace pipo {

enum class BoardId : uint8_t {
    kUnknown = 0,
    kPipoV0 = 1,  // first build: power rail on GPIO1, touch found at boot, no gauge
    kPipoV1 = 2,  // the default: PNP rail on GPIO0, touch GPIO3, buzzer GPIO4, LiPo + gauge on GPIO1
    kLeorLegacy = 3,  // the original Leor: rail on GPIO1, touch GPIO0, buzzer GPIO3, no gauge
    kCustom = 200,  // your own wiring, see board_custom.cpp
};

struct BoardProfile {
    BoardId id;
    const char* name;
    BoardConfig config;
};

// The board a fresh device (nothing stored yet) claims on its first boot.
// Set it to the board you are about to flash over USB for the first time;
// BoardId::kCustom for your own hardware (README.md, "Custom hardware").
// A build for another board can pick it without editing this file:
//   idf.py -B build/leor-legacy -DPIPO_FIRST_BOOT_BOARD=kLeorLegacy build
#ifndef PIPO_FIRST_BOOT_BOARD
#define PIPO_FIRST_BOOT_BOARD kPipoV1
#endif
constexpr BoardId kFirstBootBoard = BoardId::PIPO_FIRST_BOOT_BOARD;

// Re-claim kFirstBootBoard even when a board is already stored, for moving a
// chip to other hardware. Flash such a build over USB only, never as an OTA
// release, and set it back to false afterwards.
constexpr bool kForceFirstBootBoard = false;

// Defined in board_custom.cpp.
BoardConfig custom_board();

// nullptr when this firmware does not know the id.
const BoardProfile* find_board(BoardId id);

// Drives no pins at all: used when the stored board is unknown to this
// firmware, so BLE stays up for an OTA fix without risking the hardware.
BoardConfig safe_mode_config();

}  // namespace pipo
