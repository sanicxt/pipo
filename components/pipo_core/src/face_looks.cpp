#include "pipo/face_looks.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pipo {

namespace {

const Look kLooks[LOOK_COUNT] = {
    // ox, oy, h, w, slope top/bottom, radius top/bottom, bend, fold, star
    /* NORMAL */ {{-3, 0, 38, 29, 0, 0, 14, 14}, {-3, 0, 38, 29, 0, 0, 14, 14},
                  {}, {}, 0, MOUTH_SMILE, Fx::kNone, Act::kIdle, ANTIC_NONE, 0, 0},
    /* ANGRY: more of a pout than a threat */
    {{-3, 2, 26, 31, 42, 0, 3, 13}, {-3, 2, 26, 31, 42, 0, 3, 13},
     {}, {}, 8, MOUTH_POUT, Fx::kAnger, Act::kPout, ANTIC_SQUASH, -1, 3},
    /* GLEE */ {{-3, 1, 36, 33, 0, 0, 16, 16}, {-3, 1, 36, 33, 0, 0, 16, 16},
                {24, -2, 4, 14}, {24, -2, 4, 14}, 10, MOUTH_GRIN, Fx::kSparkles, Act::kHop, ANTIC_SQUASH, 1, 5},
    /* HAPPY: cheeks push the lower lids up */
    {{-3, -1, 30, 31, 0, 0, 15, 5, 5}, {-3, -1, 30, 31, 0, 0, 15, 5, 5},
     {}, {}, 9, MOUTH_GRIN, Fx::kNone, Act::kHop, ANTIC_SQUINT, 1, 3},
    /* SAD: puppy eyes */ {{-3, 2, 32, 30, -30, 0, 6, 15}, {-3, 2, 32, 30, -30, 0, 6, 15},
                           {23, -7, 1, 14}, {23, -7, 1, 14}, 0, MOUTH_FROWN, Fx::kGloom, Act::kSigh, ANTIC_STRETCH, -1, -4},
    /* WORRIED */ {{-3, 1, 31, 27, 0, 0, 13, 13}, {-3, 0, 35, 28, 0, 0, 14, 14},
                   {23, -6, 1, 13}, {26, -7, 1, 13}, 0, MOUTH_WAVY, Fx::kDrop, Act::kFret, ANTIC_STRETCH, -1, -3},
    /* FOCUSED: tongue out, trying hard */
    {{-3, 2, 22, 30, 14, 0, 4, 11}, {-3, 2, 22, 30, 14, 0, 4, 11},
     {15, 5, 0, 17}, {15, 5, 0, 17}, 0, MOUTH_BLEP, Fx::kNone, Act::kPeer, ANTIC_SQUINT, 0, 4},
    /* ANNOYED */ {{-3, 3, 17, 31, 0, 0, 2, 13}, {-3, 3, 13, 31, 10, 0, 2, 11},
                   {12, 1, 0, 18}, {9, 5, 0, 18}, 0, MOUTH_POUT, Fx::kAnger, Act::kPout, ANTIC_LOOKAWAY, -1, -2},
    /* SURPRISED */ {{-5, 4, 40, 33, 0, 0, 16, 16}, {-5, 4, 40, 33, 0, 0, 16, 16},
                     {24, -1, 4, 14}, {24, -1, 4, 14}, 0, MOUTH_O, Fx::kBang, Act::kJump, ANTIC_SQUASH, 0, 6},
    /* SKEPTIC: one brow up */ {{-3, 2, 20, 30, 8, 0, 3, 11}, {-3, 2, 34, 29, 0, 0, 14, 14},
                                {12, 4, 0, 17}, {23, 2, 5, 16}, 0, MOUTH_SMIRK, Fx::kNone, Act::kDoubt, ANTIC_LOOKAWAY, 0, 0},
    /* FRUSTRATED */ {{-4, 1, 25, 11, 0, 0, 5, 5, 0, 12}, {-4, 1, 25, 11, 0, 0, 5, 5, 0, 12},
                      {20, 6, 0, 17}, {20, 6, 0, 17}, 0, MOUTH_ZIGZAG, Fx::kSteam, Act::kRage, ANTIC_SQUASH, -1, 2},
    /* UNIMPRESSED */ {{-3, 4, 17, 32, 0, 0, 1, 14}, {-3, 4, 17, 32, 0, 0, 1, 14},
                       {}, {}, 0, MOUTH_FLAT, Fx::kDots, Act::kEyeRoll, ANTIC_LOOKAWAY, 0, -2},
    /* SLEEPY */ {{-3, 5, 6, 27, 0, 0, 3, 3, -5}, {-3, 5, 6, 27, 0, 0, 3, 3, -5},
                  {}, {}, 8, MOUTH_TINY, Fx::kSnooze, Act::kDoze, ANTIC_STRETCH, 0, -4},
    /* SUSPICIOUS */ {{-3, 1, 15, 32, 12, 0, 4, 9}, {-3, 1, 15, 32, 12, 0, 4, 9},
                      {13, 5, 0, 16}, {13, 5, 0, 16}, 0, MOUTH_FLAT, Fx::kNone, Act::kSneak, ANTIC_LOOKAWAY, 0, 4},
    /* SQUINT */ {{-3, 2, 33, 28, 0, 0, 14, 14}, {-1, 2, 14, 25, 0, 0, 7, 7},
                  {21, 0, 4, 14}, {13, 3, 0, 15}, 0, MOUTH_OOO, Fx::kNone, Act::kPeer, ANTIC_SQUINT, 0, 8},
    /* FURIOUS */ {{-3, 3, 26, 33, 60, 0, 2, 12}, {-3, 3, 26, 33, 60, 0, 2, 12},
                   {19, 12, 0, 22}, {19, 12, 0, 22}, 0, MOUTH_GRIT, Fx::kSteam, Act::kRage, ANTIC_SQUASH, -1, 7},
    /* SCARED */ {{-4, 0, 36, 27, 0, 0, 13, 13}, {-4, 0, 36, 27, 0, 0, 13, 13},
                  {25, -8, 1, 12}, {25, -8, 1, 12}, 0, MOUTH_WAVY, Fx::kGloom, Act::kHide, ANTIC_SQUASH, -1, -9},
    /* AWE */ {{-4, 1, 39, 34, 0, 0, 17, 17}, {-4, 1, 39, 34, 0, 0, 17, 17},
               {}, {}, 7, MOUTH_OPEN, Fx::kSparkles, Act::kWonder, ANTIC_SQUASH, 1, 7},
    /* JOY */ {{-3, 0, 8, 31, 0, 0, 4, 4, 14}, {-3, 0, 8, 31, 0, 0, 4, 4, 14},
               {}, {}, 10, MOUTH_GRIN, Fx::kNotes, Act::kDance, ANTIC_SQUINT, 1, 4},
    /* SERENE */ {{-3, 3, 6, 28, 0, 0, 3, 3, -8}, {-3, 3, 6, 28, 0, 0, 3, 3, -8},
                  {}, {}, 9, MOUTH_SMILE, Fx::kNotes, Act::kSwoon, ANTIC_NONE, 0, -1},
    /* SQUEEZE */ {{-8, 0, 25, 8, 0, 0, 4, 4, 0, 13}, {-8, 0, 25, 8, 0, 0, 4, 4, 0, 13},
                   {}, {}, 10, MOUTH_W, Fx::kNone, Act::kTense, ANTIC_SQUASH, 1, 3},
    /* BLANK */ {{-2, 0, 11, 9, 0, 0, 5, 5}, {-2, 0, 11, 9, 0, 0, 5, 5},
                 {}, {}, 0, MOUTH_TINY, Fx::kDots, Act::kIdle, ANTIC_STRETCH, 0, -3},
    /* SPARKLE */ {{-4, -1, 42, 34, 0, 0, 17, 17, 0, 0, 1}, {-4, -1, 42, 34, 0, 0, 17, 17, 0, 0, 1},
                   {}, {}, 10, MOUTH_W, Fx::kSparkles, Act::kWonder, ANTIC_SQUASH, 1, 6},
    // Effects
    /* uwu */ {{-3, 0, 7, 28, 0, 0, 3, 3, -11}, {-3, 0, 7, 28, 0, 0, 3, 3, -11},
               {}, {}, 10, MOUTH_W, Fx::kHearts, Act::kSwoon, ANTIC_NONE, 1, 2},
    /* xd */ {{-8, 0, 28, 9, 0, 0, 4, 4, 0, 15}, {-8, 0, 28, 9, 0, 0, 4, 4, 0, 15},
              {}, {}, 8, MOUTH_D, Fx::kNone, Act::kGiggle, ANTIC_SQUASH, 1, 4},
    /* dizzy: small hub inside the spiral */
    {{-3, 0, 6, 6, 0, 0, 3, 3}, {-3, 0, 6, 6, 0, 0, 3, 3}, {}, {}, 0, MOUTH_WAVY, Fx::kNone, Act::kSwoon, ANTIC_NONE, 0, 0},
    /* cry */ {{-3, 1, 31, 31, -28, 0, 6, 15}, {-3, 1, 31, 31, -28, 0, 6, 15},
               {22, -8, 1, 14}, {22, -8, 1, 14}, 8, MOUTH_FROWN, Fx::kNone, Act::kSob, ANTIC_STRETCH, -1, -3},
    /* love: the hearts cover these */
    {{-3, 0, 4, 4, 0, 0, 2, 2}, {-3, 0, 4, 4, 0, 0, 2, 2}, {}, {}, 10, MOUTH_W, Fx::kHearts, Act::kHeartbeat, ANTIC_NONE, 1, 6},
    /* curious */ {{-3, 1, 33, 27, 0, 0, 13, 13}, {-4, 1, 40, 32, 0, 0, 16, 16},
                   {}, {}, 7, MOUTH_OOO, Fx::kQuestion, Act::kPeek, ANTIC_LOOKAWAY, 0, 6},
    /* confused */ {{-3, 2, 34, 29, 0, 0, 14, 14}, {-3, 2, 22, 28, 0, 0, 5, 11},
                    {22, -3, 3, 14}, {14, 4, 0, 16}, 0, MOUTH_WAVY, Fx::kQuestion, Act::kPuzzle, ANTIC_NONE, 0, 0},
    /* nervous */ {{-3, 0, 32, 25, 0, 0, 12, 12}, {-3, 0, 32, 25, 0, 0, 12, 12},
                   {22, -7, 1, 12}, {22, -7, 1, 12}, 0, MOUTH_GRIT, Fx::kDrop, Act::kFret, ANTIC_NONE, -1, -4},
    /* raised brows */ {{-3, 4, 33, 29, 0, 0, 14, 14}, {-3, 4, 33, 29, 0, 0, 14, 14},
                        {21, 0, 5, 17}, {21, 0, 5, 17}, 0, MOUTH_SMIRK, Fx::kNone, Act::kDoubt, ANTIC_NONE, 0, 3},
};

// t in 1/20 s, then x, y (px), roll, yaw (degrees), width and height stretch
// (%), eyelids (%) and mouth. Eased between keys; the last key closes the loop, so it
// repeats the first.
struct Key {
  uint8_t t;
  int8_t x, y, roll, yaw, sx, sy;
  uint8_t open;
  uint8_t mouth = 0;  // px it opens in a round yawn or wail, 0 = its usual shape
};
struct ActKeys {
  const Key* keys;
  uint8_t n;
};

const Key kIdleKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100}, {40, 0, 0, 0, 0, 0, 0, 100}};
const Key kHopKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},     {3, 0, 3, 0, 0, 12, -16, 85},  {6, 0, -8, -6, 0, -8, 14, 100},
                        {9, 0, 3, 0, 0, 12, -14, 90},   {12, 0, -8, 6, 0, -8, 14, 100}, {15, 0, 3, 0, 0, 10, -12, 90},
                        {18, 0, 0, 0, 0, 0, 0, 100},    {40, 0, 0, 0, 0, 0, 0, 100}};
const Key kDanceKeys[] = {{0, -9, 1, -9, 0, 5, -8, 100}, {4, 0, -5, 0, 0, -4, 8, 100}, {8, 9, 1, 9, 0, 5, -8, 100},
                          {12, 0, -5, 0, 0, -4, 8, 100}, {16, -9, 1, -9, 0, 5, -8, 100}};
const Key kPoutKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},      {6, 0, 1, 0, 0, 10, -8, 100},   {10, -7, 1, -5, -34, 6, -4, 100},
                         {30, -8, 2, -5, -36, 6, -5, 100}, {33, -6, 1, -4, -10, 4, -3, 60}, {42, -6, 1, -4, -8, 4, -3, 60},
                         {46, -8, 2, -5, -36, 6, -5, 100}, {62, -7, 1, -4, -34, 6, -4, 100}, {70, 0, 0, 0, 0, 0, 0, 100}};
const Key kRageKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},    {4, -2, 1, -2, 0, 3, -3, 95},  {5, 2, 1, 2, 0, 4, -4, 95},
                         {6, -2, 2, -2, 0, 5, -6, 90},  {7, 2, 2, 2, 0, 6, -8, 90},    {8, -3, 3, -3, 0, 8, -10, 85},
                         {9, 3, 3, 3, 0, 10, -12, 85},  {10, -3, 4, -3, 0, 12, -14, 80}, {13, 0, -7, 0, 0, 6, 18, 100},
                         {16, 0, 6, 0, 0, 16, -18, 85}, {19, 0, -2, 0, 0, -3, 5, 100}, {22, 0, 0, 0, 0, 0, 0, 100},
                         {34, 0, 0, 0, 0, 0, 0, 100}};
const Key kHideKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},   {2, -1, 0, 0, 0, 0, 0, 100},   {3, 1, 1, 0, 0, 0, 0, 100},
                         {4, -1, 0, 0, 0, 0, 0, 100},  {5, 1, 1, 0, 0, 0, 0, 100},    {9, 0, 44, 0, 0, 10, -12, 100},
                         {22, 0, 44, 0, 0, 0, 0, 100}, {30, 0, 22, 0, -12, 0, 6, 100}, {31, 1, 22, 0, -12, 0, 6, 100},
                         {32, -1, 22, 0, -10, 0, 6, 100}, {33, 1, 22, 0, 8, 0, 6, 100}, {40, -1, 21, 0, 14, 0, 6, 100},
                         {41, 1, 22, 0, 14, 0, 6, 100}, {42, -1, 21, 0, 12, 0, 6, 100}, {50, 0, 0, 0, 0, 0, 0, 100},
                         {51, 1, 0, 0, 0, 0, 0, 100},  {52, -1, 1, 0, 0, 0, 0, 100},  {53, 1, 0, 0, 0, 0, 0, 100},
                         {54, -1, 1, 0, 0, 0, 0, 100}, {58, 0, 0, 0, 0, 0, 0, 100}};
const Key kSighKeys[] = {{0, 0, 2, -3, 0, 0, 0, 100},   {14, 0, -2, -3, 0, -4, 9, 100}, {19, 0, -2, -3, 0, -4, 9, 80},
                         {30, 0, 6, -5, 0, 7, -10, 60}, {48, 0, 5, -5, -8, 4, -6, 75},  {60, 0, 2, -3, 0, 0, 0, 100}};
const Key kFretKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},  {6, -5, 1, -3, -20, 0, 0, 100}, {14, -5, 1, -3, -20, 0, 0, 100},
                         {17, 5, 0, 3, 20, 0, 0, 100}, {25, 5, 0, 3, 20, 0, 0, 100}, {28, 0, 2, 0, 0, 4, -8, 60},
                         {31, 0, 0, 0, 0, 0, 0, 100}, {46, 0, 0, 0, 0, 0, 0, 100}};
const Key kPeerKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},     {10, 3, 1, 5, 6, 14, 14, 85},  {26, 3, 1, 5, 6, 16, 16, 80},
                         {28, 3, 1, 5, 6, 16, 16, 10},   {30, 3, 1, 5, 6, 16, 16, 90},  {40, -3, 1, -4, -8, 14, 14, 85},
                         {54, -3, 1, -4, -8, 14, 14, 85}, {64, 0, 0, 0, 0, 0, 0, 100}};
const Key kJumpKeys[] = {{0, 0, 4, 0, 0, 14, -20, 100}, {3, 0, -9, 0, 0, -10, 18, 100}, {7, 0, 2, 0, 0, 8, -8, 100},
                         {10, 0, 0, 0, 0, 0, 0, 100},   {30, 0, 0, 0, 0, 2, 2, 100},    {32, 0, 0, 0, 0, 2, 2, 5},
                         {34, 0, 0, 0, 0, 2, 2, 100},   {36, 0, 0, 0, 0, 2, 2, 5},      {38, 0, -1, 0, 0, 4, 5, 100},
                         {60, 0, 0, 0, 0, 0, 0, 100},   {64, 0, 4, 0, 0, 14, -20, 100}};
const Key kDoubtKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},   {8, -3, 0, -9, -8, 0, 0, 100}, {24, -3, 2, -9, -12, 0, -4, 80},
                          {38, -3, -2, -9, -4, 0, 4, 100}, {52, -2, 0, -7, 6, 0, 0, 90}, {62, 0, 0, 0, 0, 0, 0, 100}};
const Key kEyeRollKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},     {6, -9, -2, -3, -16, 0, 0, 100}, {11, -5, -9, 0, -8, 0, 8, 120},
                            {16, 5, -9, 0, 8, 0, 8, 120},   {21, 9, -2, 3, 16, 0, 0, 100},   {26, 5, 3, 2, 8, 5, -10, 60},
                            {44, 4, 4, 2, 8, 5, -10, 55},   {52, 0, 0, 0, 0, 0, 0, 100},     {74, 0, 0, 0, 0, 0, 0, 100}};
const Key kDozeKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},   {20, 1, 6, 5, 0, 4, -6, 100},  {34, 2, 11, 9, 0, 6, -9, 100},
                         {36, 0, -5, -3, 0, -6, 22, 100}, {40, 0, 0, 0, 0, 0, 0, 100}, {48, 0, -2, 0, 0, 0, 0, 100, 2},
                         {56, 0, -8, -4, 0, -5, 12, 100, 17}, {66, 0, -8, -4, 0, -5, 14, 100, 19}, {72, 0, 1, 0, 0, 5, -8, 100, 0},
                         {92, -1, 7, -7, 0, 4, -7, 100}, {110, 0, 0, 0, 0, 0, 0, 100}};
const Key kSneakKeys[] = {{0, -10, 1, -3, -22, 0, 0, 100}, {16, -10, 1, -3, -22, 0, -6, 80}, {24, 10, 1, 3, 22, 0, 0, 100},
                          {40, 10, 1, 3, 22, 0, -6, 80},   {48, -10, 1, -3, -22, 0, 0, 100}};
const Key kSwoonKeys[] = {{0, -5, 1, -7, -5, 2, -3, 100}, {13, 0, -2, 0, 0, -2, 4, 100}, {26, 5, 1, 7, 5, 2, -3, 100},
                          {39, 0, -2, 0, 0, -2, 4, 100},  {52, -5, 1, -7, -5, 2, -3, 100}};
const Key kHeartbeatKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},   {3, 0, -2, -3, 0, 15, 15, 100}, {6, 0, 0, 0, 0, 0, 0, 100},
                              {9, 0, -2, 3, 0, 18, 18, 100}, {13, 0, 0, 0, 0, 0, 0, 100},   {24, 0, 0, 0, 0, 0, 0, 100}};
const Key kTenseKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},   {3, -1, 1, 0, 0, 6, -6, 100}, {4, 1, 1, 0, 0, 8, -8, 100},
                          {5, -1, 2, 0, 0, 10, -10, 100}, {6, 1, 2, 0, 0, 12, -12, 100}, {7, -1, 2, 0, 0, 12, -14, 100},
                          {8, 1, 2, 0, 0, 12, -14, 100}, {12, 0, -4, 0, 0, -6, 10, 100}, {16, 0, 0, 0, 0, 0, 0, 100},
                          {30, 0, 0, 0, 0, 0, 0, 100}};
const Key kWonderKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},   {24, 0, -3, -4, -5, 10, 12, 105}, {44, 0, -3, 4, 5, 13, 15, 105},
                           {47, 0, -2, 4, 5, 13, 11, 8}, {50, 0, -3, 4, 5, 13, 15, 105},   {70, 0, 0, 0, 0, 0, 0, 100}};
const Key kPeekKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},    {7, -12, 2, -13, -22, 5, 5, 100}, {22, -13, 1, -14, -24, 7, 7, 100},
                         {24, -13, 2, -14, -24, 7, 3, 8}, {26, -13, 1, -14, -24, 7, 7, 100}, {36, 12, 2, 13, 22, 5, 5, 100},
                         {52, 13, 1, 14, 24, 7, 7, 100}, {62, 0, 0, 0, 0, 0, 0, 100}};
const Key kPuzzleKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},   {8, -4, 1, -14, 0, 0, 0, 100}, {24, -4, 1, -14, 0, 0, 0, 100},
                           {26, -2, 2, -8, 0, 3, -6, 8}, {28, 3, 1, 10, 0, 0, 0, 100},  {32, 4, 1, 14, 0, 0, 0, 100},
                           {50, 4, 1, 14, 0, 0, 0, 100}, {58, 0, 0, 0, 0, 0, 0, 100}};
const Key kGiggleKeys[] = {{0, 0, 0, -5, 0, 0, 0, 100}, {2, 0, -5, -5, 0, -4, 8, 100}, {4, 0, 2, 0, 0, 7, -9, 100},
                           {6, 0, -5, 5, 0, -4, 8, 100}, {8, 0, 2, 5, 0, 7, -9, 100},   {10, 0, -5, 0, 0, -4, 8, 100},
                           {12, 0, 0, -5, 0, 0, 0, 100}};
const Key kSobKeys[] = {{0, 0, 1, 0, 0, 0, 0, 100},   {10, 0, -2, 0, 0, -4, 8, 100}, {13, 0, -5, 0, 0, -5, 12, 90, 4},
                        {16, 0, 2, 0, 0, 8, -10, 55, 14}, {18, 0, 0, 0, 0, 5, -5, 60, 9},  {21, 0, 2, 0, 0, 8, -10, 55, 14},
                        {25, 0, 2, 0, 0, 4, -6, 70, 5},
                        {32, 0, 1, 0, 0, 0, 0, 100}};

const Key kScanKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},      {24, 0, 0, 0, 0, 0, 0, 100},   {30, -9, 0, 0, -20, 0, 0, 100},
                         {50, -9, 0, 0, -20, 0, 0, 100}, {58, 9, 0, 0, 20, 0, 0, 100},  {78, 9, 0, 0, 20, 0, 0, 100},
                         {84, 0, 0, 0, 0, 0, 0, 100},    {120, 0, 0, 0, 0, 0, 0, 100}};
const Key kServoKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},   {4, 0, -7, 0, 0, 0, 0, 100},  {8, 0, 2, 0, 0, 0, 0, 100},
                          {12, 0, -7, 0, 0, 0, 0, 100}, {16, 0, 0, 0, 0, 0, 0, 100},  {22, -6, 0, -11, 0, 0, 0, 100},
                          {28, 6, 0, 11, 0, 0, 0, 100}, {34, 0, 0, 0, 0, 0, 0, 100},  {48, 0, 0, 0, 0, 0, 0, 100}};
const Key kBoogieKeys[] = {{0, -11, 3, 0, 0, 0, 0, 100}, {5, -11, -6, 0, 0, 0, 0, 100}, {10, 11, -6, 0, 0, 0, 0, 100},
                           {15, 11, 3, 0, 0, 0, 0, 100}, {20, 0, 3, -13, 0, 0, 0, 100}, {25, 0, 3, 13, 0, 0, 0, 100},
                           {30, -11, 3, 0, 0, 0, 0, 100}};
const Key kWiggleKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},    {34, 0, 0, 0, 0, 0, 0, 100},   {37, 0, 3, 0, 0, 14, -16, 100},
                           {41, 0, -7, 0, 0, -8, 14, 100}, {45, 0, 2, 0, 0, 10, -12, 100}, {49, 0, 0, 0, 0, 0, 0, 100},
                           {76, 0, 0, 0, 0, 0, 0, 100},   {79, -3, 0, -9, 0, 0, 0, 100}, {83, 3, 0, 9, 0, 0, 0, 100},
                           {87, -2, 0, -6, 0, 0, 0, 100}, {91, 0, 0, 0, 0, 0, 0, 100},   {120, 0, 0, 0, 0, 0, 0, 100}};
const Key kBoingKeys[] = {{0, 0, 0, 0, 0, 0, 0, 100},      {3, 0, 6, 0, 0, 22, -30, 100},  {7, 0, -11, -8, 0, -12, 24, 100},
                          {11, 0, 6, 0, 0, 22, -28, 100},  {15, 0, -11, 8, 0, -12, 24, 100}, {19, 0, 6, 0, 0, 18, -22, 100},
                          {23, 0, -3, 0, 0, -6, 10, 100},  {27, 0, 1, 0, 0, 5, -6, 100},   {31, 0, 0, 0, 0, 0, 0, 100},
                          {44, 0, 0, 0, 0, 0, 0, 100}};

#define ACT(k) {k, sizeof(k) / sizeof(k[0])}
const ActKeys kActs[static_cast<int>(Act::kCount)] = {
    ACT(kIdleKeys),  ACT(kHopKeys),    ACT(kDanceKeys), ACT(kPoutKeys),      ACT(kRageKeys),   ACT(kHideKeys),
    ACT(kSighKeys),  ACT(kFretKeys),   ACT(kPeerKeys),  ACT(kJumpKeys),      ACT(kDoubtKeys),  ACT(kEyeRollKeys),
    ACT(kDozeKeys),  ACT(kSneakKeys),  ACT(kSwoonKeys), ACT(kHeartbeatKeys), ACT(kTenseKeys),  ACT(kWonderKeys),
    ACT(kPeekKeys),  ACT(kPuzzleKeys), ACT(kGiggleKeys), ACT(kSobKeys),
    ACT(kScanKeys),  ACT(kServoKeys),  ACT(kBoogieKeys), ACT(kWiggleKeys),   ACT(kBoingKeys)};
#undef ACT

const EyeStyle kStyles[kEyeStyles] = {
    /* big round eyes, soft and springy */
    {"bubble", 1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f, 17.0f, 0.55f, 1.0f, 1.0f, 1.0f,
     3.0f, 12.0f, 4.0f, false, false, Act::kPuzzle, Act::kHop, Act::kDance},
    /* wide little screens that snap into place and hold */
    {"robo", 1.2f, 0.84f, 4.0f, 0.42f, 1.25f, 1.1f, 0.0f, 0.85f, 32.0f, 0.9f, 1.0f, 1.0f, 2.8f,
     4.0f, 24.0f, 14.0f, true, false, Act::kScan, Act::kServo, Act::kBoogie},
    /* tiny eyes far apart, always blushing, made of jelly */
    {"bean", 0.6f, 0.68f, 3.0f, 1.0f, 0.9f, 0.8f, 0.9f, 0.9f, 14.0f, 0.3f, 1.1f, 1.15f, 1.0f,
     2.4f, 14.0f, 5.0f, false, true, Act::kWiggle, Act::kBoing, Act::kDance},
};

// Unit heart outline, every other point of the classic parametric heart
// x = 16 sin^3 t, y = -(13 cos t - 5 cos 2t - 2 cos 3t - cos 4t).
const Vec2 kHeart[20] = {
    {0.0f, -5.0f},    {0.9f, -7.71f},   {2.74f, -9.99f},  {5.66f, -11.61f},  {9.2f, -11.8f},
    {12.62f, -10.36f}, {15.1f, -7.56f}, {16.0f, -4.0f},   {15.1f, -0.26f},   {9.2f, 6.56f},
    {0.0f, 17.0f},    {-9.2f, 6.56f},   {-15.1f, -0.26f}, {-16.0f, -4.0f},   {-15.1f, -7.56f},
    {-12.62f, -10.36f}, {-9.2f, -11.8f}, {-5.66f, -11.61f}, {-2.74f, -9.99f}, {-0.9f, -7.71f},
};

float frac(float v) { return v - std::floor(v); }
// 0 -> 1 -> 0 over one loop, without trig.
float hump(float p) { return 4.0f * p * (1.0f - p); }

}  // namespace

const Look& face_look(int index) { return kLooks[index >= 0 && index < LOOK_COUNT ? index : 0]; }

float act_length(Act act) {
  const ActKeys& a = kActs[static_cast<int>(act) < static_cast<int>(Act::kCount) ? static_cast<int>(act) : 0];
  return a.keys[a.n - 1].t * 0.05f;
}

const EyeStyle& eye_style(int index) { return kStyles[index >= 0 && index < kEyeStyles ? index : 0]; }

int eye_style_from_name(const char* name) {
  for (int i = 0; i < kEyeStyles; ++i) {
    if (std::strcmp(name, kStyles[i].name) == 0) return i;
  }
  return -1;
}

Act styled_act(Act act, const EyeStyle& st) {
  return act == Act::kIdle ? st.idle : act == Act::kHop ? st.happy : act == Act::kDance ? st.dance : act;
}

EyeShape style_eye(const EyeShape& s, const EyeStyle& st) {
  EyeShape o = s;
  if (s[kFold] > 1.0f) {  // > <
    o.p[kW] *= st.line;
    o.p[kH] *= 0.4f + 0.6f * st.h;
    o.p[kFold] *= 0.4f + 0.6f * st.h;
  } else if (s[kH] > 12.0f) {  // open
    o.p[kW] *= st.w;
    o.p[kH] *= st.h;
  } else if (std::fabs(s[kBend]) > 1.0f) {  // closed arc
    o.p[kW] *= 0.35f + 0.65f * st.w;
    o.p[kH] *= st.line;
    o.p[kBend] *= 0.35f + 0.65f * st.h;
  }
  o.p[kRt] *= st.corner;
  o.p[kRb] *= st.corner;
  o.p[kOx] -= st.apart;
  return o;
}

void style_brow(const int8_t* brow, const EyeStyle& st, float out[kBrowParams]) {
  out[kBrowY] = brow[kBrowY] * (0.3f + 0.7f * st.h);
  out[kBrowTilt] = brow[kBrowTilt];
  out[kBrowArch] = brow[kBrowArch];
  out[kBrowLen] = brow[kBrowLen] * st.brow;
}

ActPose act_pose(Act act, float t, float snap) {
  const ActKeys& a = kActs[static_cast<int>(act) < static_cast<int>(Act::kCount) ? static_cast<int>(act) : 0];
  const float len = a.keys[a.n - 1].t;
  float at = t * 20.0f;
  at -= len * std::floor(at / len);
  int i = 1;
  while (i < a.n - 1 && at > a.keys[i].t) ++i;
  const Key& p = a.keys[i - 1];
  const Key& q = a.keys[i];
  float u = std::clamp((at - p.t) / static_cast<float>(q.t - p.t) * snap, 0.0f, 1.0f);
  u = u * u * (3.0f - 2.0f * u);
  const auto mix = [u](float from, float to) { return from + (to - from) * u; };
  ActPose o;
  o.x = mix(p.x, q.x);
  o.y = mix(p.y, q.y);
  o.roll = mix(p.roll, q.roll);
  o.yaw = mix(p.yaw, q.yaw);
  o.sx = mix(p.sx, q.sx) * 0.01f;
  o.sy = mix(p.sy, q.sy) * 0.01f;
  o.open = mix(p.open, q.open) * 0.01f;
  o.mouth = mix(p.mouth, q.mouth);
  return o;
}

EyeShape look_eye(const int8_t* v) {
  EyeShape s;
  for (int i = 0; i < kEyeParams; ++i) s.p[i] = v[i];
  s.p[kSt] *= 0.01f;
  s.p[kSb] *= 0.01f;
  return s;
}

EyeShape scale_eye(const EyeShape& s, float sx, float sy, float open, float mirror, bool flat_lids) {
  EyeShape o;
  const float rs = std::min(sx, sy);
  // A closing lid ends in a soft downward arc instead of a flat line.
  const float shut = open < 0.4f ? 1.0f - open * 2.5f : 0.0f;
  const float full = s[kH] * sy;
  o.p[kW] = s[kW] * sx;
  o.p[kH] = std::max(std::min(full, 3.4f * rs + 0.4f), full * open);
  o.p[kOx] = s[kOx] * sx * mirror;
  o.p[kOy] = s[kOy] * sy;
  o.p[kSt] = s[kSt] * mirror * (1.0f - shut);
  o.p[kSb] = s[kSb] * mirror * (1.0f - shut);
  o.p[kRt] = std::max(0.0f, s[kRt] * rs);
  o.p[kRb] = std::max(0.0f, s[kRb] * rs);
  // Only tall eyes need it; arcs and dots already have a shape of their own.
  const float lid = s[kH] > 12.0f && s[kFold] < 1.0f && !flat_lids ? shut * 6.0f : 0.0f;
  o.p[kBend] = (s[kBend] * (1.0f - (lid > 0.0f ? shut : 0.0f)) - lid) * sy;
  o.p[kFold] = s[kFold] * sx * mirror;
  o.p[kStar] = open > 0.5f ? s[kStar] : 0.0f;
  return o;
}

void build_brow(Path& path, const float* brow, float cx, float cy, float sx, float sy, float mirror) {
  path.clear();
  const float half = brow[kBrowLen] * 0.5f * sx;
  if (half < 1.5f) return;
  Vec2 line[7];
  for (int i = 0; i < 7; ++i) {
    const float u = -1.0f + i / 3.0f;
    line[i] = Vec2{cx + (u * half - 3.0f * sx) * mirror,
                   cy + (-brow[kBrowY] + brow[kBrowTilt] * 0.5f * u - brow[kBrowArch] * (1.0f - u * u)) * sy};
  }
  path.stroke(line, 7, std::max(1.2f, 3.2f * std::min(sx, sy)));
}

void add_heart(Path& path, float cx, float cy, float scale) {
  for (const Vec2& h : kHeart) path.add(cx + h.x * scale, cy + (h.y - 1.0f) * scale);
  path.close_contour();
}

void draw_fx(Fx fx, float t, float amount, Path& path, void (*draw)(void*, Path&, Fill), void* ctx) {
  if (amount < 0.05f || fx == Fx::kNone) return;
  path.clear();
  const auto flush = [&](Fill fill) {
    if (path.nc) draw(ctx, path, fill);
    path.clear();
  };
  switch (fx) {
    case Fx::kHearts:
      for (int i = 0; i < 4; ++i) {
        const float p = frac(t * 0.42f + i * 0.27f);
        const float side = i & 1 ? 1.0f : -1.0f;
        const float x = side * (50.0f + 5.0f * std::sin(t * 2.0f + i * 1.9f));
        const float grow = std::min(1.0f, p * 5.0f) * std::min(1.0f, (1.0f - p) * 4.0f);
        add_heart(path, x, 18.0f - 44.0f * p, amount * grow * (i < 2 ? 0.34f : 0.22f));
      }
      flush(Fill::kSolid);
      break;
    case Fx::kSparkles: {
      static const float kAt[5][3] = {{-54, -20, 6}, {53, -17, 7}, {-57, 12, 4}, {58, 10, 5}, {0, -26, 4}};
      for (int i = 0; i < 5; ++i) {
        const float p = frac(t * 0.8f + i * 0.37f);
        add_star(path, kAt[i][0], kAt[i][1], amount * kAt[i][2] * hump(p) + 0.2f);
      }
      flush(Fill::kSolid);
      break;
    }
    case Fx::kNotes:
      for (int i = 0; i < 2; ++i) {
        const float p = frac(t * 0.36f + i * 0.5f);
        const float side = i ? -1.0f : 1.0f;
        const float x = side * (49.0f + 9.0f * p) + 3.0f * std::sin(t * 3.5f + i * 2.0f);
        const float y = 4.0f - 30.0f * p;
        const float s = amount * std::min(1.0f, p * 6.0f) * std::min(1.0f, (1.0f - p) * 5.0f);
        if (s < 0.3f) continue;
        path.ellipse(x, y, 2.9f * s, 2.3f * s);
        path.rrect(x + 1.5f * s, y - 10.0f * s, 1.5f, 10.0f * s, 0.0f);
        const Vec2 flag[3] = {{x + 2.0f * s, y - 9.6f * s}, {x + 5.0f * s, y - 7.6f * s}, {x + 5.6f * s, y - 4.6f * s}};
        path.stroke(flag, 3, 1.9f * s);
      }
      flush(Fill::kSolid);
      break;
    case Fx::kAnger: {
      const float s = amount * (1.0f + 0.16f * std::sin(t * 7.0f));
      for (int i = 0; i < 4; ++i) {
        const float dx = (i & 1 ? 1.0f : -1.0f) * s;
        const float dy = (i & 2 ? 1.0f : -1.0f) * s;
        const Vec2 arc[4] = {{49 + dx * 7.0f, -20 + dy * 2.2f}, {49 + dx * 3.4f, -20 + dy * 2.4f},
                             {49 + dx * 2.4f, -20 + dy * 3.4f}, {49 + dx * 2.2f, -20 + dy * 7.0f}};
        path.stroke(arc, 4, 2.2f);
      }
      flush(Fill::kSolid);
      break;
    }
    case Fx::kSteam:
      for (int i = 0; i < 4; ++i) {
        const float p = frac(t * 0.95f + (i >> 1) * 0.5f);
        const float side = i & 1 ? 1.0f : -1.0f;
        const float r = amount * (2.0f + 3.6f * p);
        path.circle(side * (46.0f + 13.0f * p), -12.0f - 9.0f * p, r);
        path.circle(side * (46.0f + 13.0f * p) + side * r, -10.0f - 9.0f * p, r * 0.7f);
        flush(p < 0.45f ? Fill::kSolid : p < 0.75f ? Fill::kDither50 : Fill::kDither25);
      }
      break;
    case Fx::kDrop: {
      const float p = frac(t * 0.55f);
      const float slide = p < 0.35f ? 0.0f : (p - 0.35f) * 1.54f;
      const float s = amount * std::min(1.0f, p * 6.0f) * std::min(1.0f, (1.0f - p) * 8.0f);
      if (s > 0.2f) add_teardrop(path, 50.0f, -14.0f + 16.0f * slide * slide, 3.9f * s, 9.5f * s);
      flush(Fill::kSolid);
      break;
    }
    case Fx::kGloom: {
      static const float kLen[5] = {13, 18, 15, 20, 11};
      for (int i = 0; i < 5; ++i) {
        const float len = amount * (kLen[i] + 2.0f * std::sin(t * 1.8f + i * 1.3f));
        path.rrect(36.0f + i * 5.0f, -33.0f, 2.0f, len, 0.0f);
      }
      flush(Fill::kDither75);
      break;
    }
    case Fx::kQuestion: {
      const float sway = std::sin(t * 2.6f);
      const float x = 50.0f + 1.5f * sway;
      const float y = -17.0f - 1.5f * std::fabs(sway);
      const float s = amount;
      const Vec2 hook[8] = {{x - 4.2f * s, y - 3.4f * s}, {x - 3.0f * s, y - 6.4f * s}, {x, y - 7.6f * s},
                            {x + 3.2f * s, y - 6.2f * s}, {x + 3.9f * s, y - 3.0f * s}, {x + 2.0f * s, y - 0.4f * s},
                            {x + 0.2f * s, y + 1.2f * s}, {x, y + 3.6f * s}};
      path.stroke(hook, 8, 2.6f * s);
      path.circle(x, y + 7.2f * s, 1.7f * s);
      flush(Fill::kSolid);
      break;
    }
    case Fx::kBang: {
      // Pops in with an overshoot, then stays, trembling a little.
      const float pop = t < 0.3f ? 1.0f + 2.6f * hump(t / 0.3f) * (1.0f - t / 0.3f) : 1.0f;
      const float s = amount * pop;
      for (int i = 0; i < 2; ++i) {
        const float x = 48.0f + i * 7.5f;
        const float y = -17.0f - i * 1.0f;
        const float lean = 1.0f + i * 0.8f;
        path.add(x + (lean - 2.0f) * s, y - 8.0f * s);
        path.add(x + (lean + 2.0f) * s, y - 8.0f * s);
        path.add(x + 1.0f * s, y + 2.6f * s);
        path.add(x - 1.0f * s, y + 2.6f * s);
        path.close_contour();
        path.circle(x - 0.4f * s, y + 6.2f * s, 1.7f * s);
      }
      flush(Fill::kSolid);
      break;
    }
    case Fx::kDots: {
      const float p = frac(t * 0.45f) * 5.0f;
      for (int i = 0; i < 3; ++i) {
        const float s = std::clamp(p - i, 0.0f, 1.0f) * std::clamp((5.0f - p) * 2.0f, 0.0f, 1.0f);
        if (s > 0.2f) path.circle(40.0f + i * 7.0f, -22.0f, 2.1f * s * amount);
      }
      flush(Fill::kSolid);
      break;
    }
    case Fx::kSnooze: {
      // The bubble swells with each breath out and never quite pops.
      const float r = amount * (3.2f + 3.6f * (0.5f + 0.5f * std::sin(t * 2.0f)));
      const float bx = 4.0f + r * 0.8f;
      const float by = 17.0f + r * 0.2f;
      path.circle(bx, by, r);
      path.circle(bx, by, std::max(0.0f, r - 1.4f), true);
      flush(Fill::kSolid);
      for (int i = 0; i < 2; ++i) {
        const float p = frac(t * 0.3f + i * 0.5f);
        const float z = amount * (2.4f + 2.8f * p) * std::min(1.0f, (1.0f - p) * 5.0f);
        const float x = 38.0f + 18.0f * p + 2.0f * std::sin(t * 2.0f + i * 2.0f);
        const float y = 0.0f - 26.0f * p;
        const Vec2 zed[4] = {{x - z, y - z}, {x + z, y - z}, {x - z, y + z}, {x + z, y + z}};
        // Three strokes; one polyline would pinch at the sharp corners.
        for (int k = 0; k < 3; ++k) path.stroke(&zed[k], 2, 1.5f);
      }
      flush(Fill::kSolid);
      break;
    }
    case Fx::kNone:
      break;
  }
}

void draw_little_face(Canvas& canvas, Path& path, const LittleFace& f) {
  if (!canvas.valid()) return;
  const Look& look = face_look(f.look);
  const EyeStyle& st = eye_style(f.style);
  const float s = f.scale * 0.9f;  // the main face's default eyes are 36 px
  const float sx = s * f.sx;
  const float sy = s * f.sy;
  const Fill hole = f.ink == Fill::kClear ? Fill::kSolid : Fill::kClear;
  for (int i = 0; i < 2; ++i) {
    const float mirror = i ? -1.0f : 1.0f;
    const float ex = f.cx - 25.5f * sx * mirror + f.look_x;
    const float ey = f.cy + f.look_y;
    if (f.look == LOOK_LOVE) {
      path.clear();
      add_heart(path, ex, ey, s * 0.95f);
      canvas.fill(path, f.ink);
    } else {
      const EyeShape eye = scale_eye(style_eye(look_eye(i ? look.right : look.left), st), sx, sy, f.open, mirror, st.shutter);
      build_eye(path, eye, ex, ey);
      canvas.fill(path, f.ink);
      if (s > 0.35f) {
        build_eye_star(path, eye, ex, ey);
        if (path.nc) canvas.fill(path, hole);
      }
    }
    float brow[kBrowParams];
    style_brow(i ? look.brow_r : look.brow_l, st, brow);
    build_brow(path, brow, ex, ey, sx, sy, mirror);
    if (path.nc) canvas.fill(path, f.ink);
    if (f.cheeks && (look.cheeks || st.blush > 0.0f) && f.ink == Fill::kSolid) {
      path.clear();
      path.ellipse(f.cx - 43.0f * sx * mirror + f.look_x, ey + 15.0f * sy, 6.0f * sx, 3.0f * sy);
      canvas.fill(path, Fill::kDither50);
    }
  }
  if (!f.mouth) return;
  const float mx = f.cx + f.look_x * 1.2f;
  const float my = f.cy + f.look_y * 1.2f + 11.0f * sy;
  if (f.mouth_open >= 0.0f) {
    path.clear();
    if (f.mouth_open >= 1.0f) path.ellipse(mx, my + f.mouth_open * 0.5f, f.mouth_open * 0.42f + 0.8f, f.mouth_open * 0.5f);
    if (path.nc) canvas.fill(path, f.ink);
    return;
  }
  build_mouth(path, look.mouth, 20.0f * st.mouth * s / 0.9f, 0.0f, mx, my);
  canvas.fill(path, f.ink);
}

}  // namespace pipo
