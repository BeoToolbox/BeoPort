// C++ port of SystemSourcesTests.cs.
#include "TestRunner.h"

#include "MlSource.h"
#include "MlipcSystem.h"

#include <cstdint>
#include <string>
#include <utility>

using namespace BeoIpcML;
using namespace testrunner;

// Tests of the pure conversions of the group system/sources (TSystem, TMlSource).

namespace {

void To255_rundet_auf(int value, int min, int max, int expected)
{
    CHECK_EQ(expected, TSystem::To255(value, min, max));
}

void From255_Floor_plus_halb(int value, int min, int max, int expected)
{
    CHECK_EQ(expected, TSystem::From255(value, min, max));
}

void AudioVideoSourceSystemStatus_Zuordnung(int value, int expected)
{
    CHECK_EQ(expected, TSystem::AudioVideoMap(value));
}

void OnOpen_Aktivator(int activator, int expected)
{
    CHECK_EQ(expected, TMlSource::ActivatorMap(activator));
}

void KeyToCommand_Zuordnung(uint8_t code, const std::string& command, int value)
{
    CHECK_EQ(std::make_pair(command, value), TMlSource::KeyCommand(code));
}

} // namespace

TEST(SystemSourcesTests, To255_rundet_auf_1) { To255_rundet_auf(0, 0, 0x48, 0); }
TEST(SystemSourcesTests, To255_rundet_auf_2) { To255_rundet_auf(1, 0, 0x48, 4); } // Ceil(255/72) = 4
TEST(SystemSourcesTests, To255_rundet_auf_3) { To255_rundet_auf(0x48, 0, 0x48, 255); }
TEST(SystemSourcesTests, To255_rundet_auf_4) { To255_rundet_auf(20, 0, 0x48, 71); } // 70,83 → 71 (rounded up)
TEST(SystemSourcesTests, To255_rundet_auf_5) { To255_rundet_auf(-7, -7, 7, 0); }
TEST(SystemSourcesTests, To255_rundet_auf_6) { To255_rundet_auf(0, -7, 7, 128); } // 127,5 → 128
TEST(SystemSourcesTests, To255_rundet_auf_7) { To255_rundet_auf(7, -7, 7, 255); }
TEST(SystemSourcesTests, To255_rundet_auf_8) { To255_rundet_auf(5, 0, 0, 0); } // max = 0 → 0

TEST(SystemSourcesTests, From255_Floor_plus_halb_1) { From255_Floor_plus_halb(0, 0, 0x48, 0); }
TEST(SystemSourcesTests, From255_Floor_plus_halb_2) { From255_Floor_plus_halb(255, 0, 0x48, 0x48); }
TEST(SystemSourcesTests, From255_Floor_plus_halb_3) { From255_Floor_plus_halb(71, 0, 0x48, 20); }
TEST(SystemSourcesTests, From255_Floor_plus_halb_4) { From255_Floor_plus_halb(128, -7, 7, 0); }
TEST(SystemSourcesTests, From255_Floor_plus_halb_5) { From255_Floor_plus_halb(0, -7, 7, -7); }
TEST(SystemSourcesTests, From255_Floor_plus_halb_6) { From255_Floor_plus_halb(255, -7, 7, 7); }
TEST(SystemSourcesTests, From255_Floor_plus_halb_7) { From255_Floor_plus_halb(100, 0, 0, 0); }

TEST(SystemSourcesTests, AudioVideoSourceSystemStatus_Zuordnung_1) { AudioVideoSourceSystemStatus_Zuordnung(0, 0); }
TEST(SystemSourcesTests, AudioVideoSourceSystemStatus_Zuordnung_2) { AudioVideoSourceSystemStatus_Zuordnung(3, 0); }
TEST(SystemSourcesTests, AudioVideoSourceSystemStatus_Zuordnung_3) { AudioVideoSourceSystemStatus_Zuordnung(4, 2); }
TEST(SystemSourcesTests, AudioVideoSourceSystemStatus_Zuordnung_4) { AudioVideoSourceSystemStatus_Zuordnung(5, 4); }
TEST(SystemSourcesTests, AudioVideoSourceSystemStatus_Zuordnung_5) { AudioVideoSourceSystemStatus_Zuordnung(6, 5); }
TEST(SystemSourcesTests, AudioVideoSourceSystemStatus_Zuordnung_6) { AudioVideoSourceSystemStatus_Zuordnung(7, 6); }
TEST(SystemSourcesTests, AudioVideoSourceSystemStatus_Zuordnung_7) { AudioVideoSourceSystemStatus_Zuordnung(8, 3); }
TEST(SystemSourcesTests, AudioVideoSourceSystemStatus_Zuordnung_8) { AudioVideoSourceSystemStatus_Zuordnung(9, 0); }

TEST(SystemSourcesTests, OnOpen_Aktivator_1) { OnOpen_Aktivator(1, 2); }
TEST(SystemSourcesTests, OnOpen_Aktivator_2) { OnOpen_Aktivator(0, -1); }
TEST(SystemSourcesTests, OnOpen_Aktivator_3) { OnOpen_Aktivator(2, 7); }
TEST(SystemSourcesTests, OnOpen_Aktivator_4) { OnOpen_Aktivator(3, 0); }
TEST(SystemSourcesTests, OnOpen_Aktivator_5) { OnOpen_Aktivator(4, -1); }

TEST(SystemSourcesTests, KeyToCommand_Zuordnung_1) { KeyToCommand_Zuordnung(0x00, "Digit", 0); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_2) { KeyToCommand_Zuordnung(0x09, "Digit", 9); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_3) { KeyToCommand_Zuordnung(0x1E, "StepUp", 0x1E); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_4) { KeyToCommand_Zuordnung(0x1F, "StepDown", 0x1F); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_5) { KeyToCommand_Zuordnung(0x32, "Rewind", 0x32); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_6) { KeyToCommand_Zuordnung(0x34, "Wind", 0x34); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_7) { KeyToCommand_Zuordnung(0x35, "Play", 0x35); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_8) { KeyToCommand_Zuordnung(0x36, "Stop", 0x36); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_9) { KeyToCommand_Zuordnung(0x5C, "Menu", 0x5C); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_10) { KeyToCommand_Zuordnung(0x7F, "Exit", 0x7F); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_11) { KeyToCommand_Zuordnung(0xC3, "ShiftDigit", 3); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_12) { KeyToCommand_Zuordnung(0xD4, "ControlYellow", 0xD4); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_13) { KeyToCommand_Zuordnung(0xD5, "ControlGreen", 0xD5); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_14) { KeyToCommand_Zuordnung(0xD8, "ControlBlue", 0xD8); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_15) { KeyToCommand_Zuordnung(0xD9, "ControlRed", 0xD9); }
TEST(SystemSourcesTests, KeyToCommand_Zuordnung_16) { KeyToCommand_Zuordnung(0x0D, "SourceControl", 0x0D); }
