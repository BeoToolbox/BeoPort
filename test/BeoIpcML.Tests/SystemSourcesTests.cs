using BeoIpcML;

namespace BeoIpcML.Tests;

/// <summary>Tests of the pure conversions of the group system/sources (TSystem, TMlSource).</summary>
public sealed class SystemSourcesTests
{
    [Theory]
    [InlineData(0, 0, 0x48, 0)]
    [InlineData(1, 0, 0x48, 4)]      // Ceil(255/72) = 4
    [InlineData(0x48, 0, 0x48, 255)]
    [InlineData(20, 0, 0x48, 71)]    // 70,83 → 71 (rounded up)
    [InlineData(-7, -7, 7, 0)]
    [InlineData(0, -7, 7, 128)]      // 127,5 → 128
    [InlineData(7, -7, 7, 255)]
    [InlineData(5, 0, 0, 0)]         // max = 0 → 0
    public void To255_rundet_auf(int value, int min, int max, int expected) =>
        Assert.Equal(expected, TSystem.To255(value, min, max));

    [Theory]
    [InlineData(0, 0, 0x48, 0)]
    [InlineData(255, 0, 0x48, 0x48)]
    [InlineData(71, 0, 0x48, 20)]
    [InlineData(128, -7, 7, 0)]
    [InlineData(0, -7, 7, -7)]
    [InlineData(255, -7, 7, 7)]
    [InlineData(100, 0, 0, 0)]
    public void From255_Floor_plus_halb(int value, int min, int max, int expected) =>
        Assert.Equal(expected, TSystem.From255(value, min, max));

    [Theory]
    [InlineData(0, 0)]
    [InlineData(3, 0)]
    [InlineData(4, 2)]
    [InlineData(5, 4)]
    [InlineData(6, 5)]
    [InlineData(7, 6)]
    [InlineData(8, 3)]
    [InlineData(9, 0)]
    public void AudioVideoSourceSystemStatus_Zuordnung(int value, int expected) =>
        Assert.Equal(expected, TSystem.AudioVideoMap(value));

    [Theory]
    [InlineData(1, 2)]
    [InlineData(0, -1)]
    [InlineData(2, 7)]
    [InlineData(3, 0)]
    [InlineData(4, -1)]
    public void OnOpen_Aktivator(int activator, int expected) =>
        Assert.Equal(expected, TMlSource.ActivatorMap(activator));

    [Theory]
    [InlineData(0x00, "Digit", 0)]
    [InlineData(0x09, "Digit", 9)]
    [InlineData(0x1E, "StepUp", 0x1E)]
    [InlineData(0x1F, "StepDown", 0x1F)]
    [InlineData(0x32, "Rewind", 0x32)]
    [InlineData(0x34, "Wind", 0x34)]
    [InlineData(0x35, "Play", 0x35)]
    [InlineData(0x36, "Stop", 0x36)]
    [InlineData(0x5C, "Menu", 0x5C)]
    [InlineData(0x7F, "Exit", 0x7F)]
    [InlineData(0xC3, "ShiftDigit", 3)]
    [InlineData(0xD4, "ControlYellow", 0xD4)]
    [InlineData(0xD5, "ControlGreen", 0xD5)]
    [InlineData(0xD8, "ControlBlue", 0xD8)]
    [InlineData(0xD9, "ControlRed", 0xD9)]
    [InlineData(0x0D, "SourceControl", 0x0D)]
    public void KeyToCommand_Zuordnung(byte code, string command, int value) =>
        Assert.Equal((command, value), TMlSource.KeyCommand(code));
}
