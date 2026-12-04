using BeoIpcML;

namespace BeoIpcML.Tests;

/// <summary>Tests of the pure calculations of the group proxies (names, TBeoTaggedArray, control commands, InfoTags).</summary>
public sealed class ProxiesTests
{
    [Fact]
    public void SetTarget_aus_Proxy_Kennung()
    {
        var (name, types) = TIpcSourceProxy.TargetNamesOf("Proxy:0001", "SourceProxy", "PcCd");
        Assert.Equal("PcCdProxy:0001", name);
        Assert.Equal("SourceProxy;PcCdProxy", types);
        Assert.Equal("PcCd", TIpcSourceProxy.TargetNameOf(name));
    }

    [Fact]
    public void SetTarget_ersetzt_altes_Ziel()
    {
        var (name, types) = TIpcSourceProxy.TargetNamesOf("PcCdProxy:0001", "SourceProxy;PcCdProxy", "PcWeb");
        Assert.Equal("PcWebProxy:0001", name);
        Assert.Equal("SourceProxy;PcWebProxy", types);
    }

    [Fact]
    public void SetTypes_haengt_Ziel_hinten_an() =>
        Assert.Equal("SourceProxy;PcSourceProxy;PcNetMusicProxy", TIpcSourceProxy.TypesOf("PcNetMusic", "SourceProxy;PcSourceProxy"));

    [Fact]
    public void SetTypes_ohne_Ziel_und_ohne_Wert()
    {
        Assert.Equal("SourceProxy", TIpcSourceProxy.TypesOf("", "SourceProxy"));
        Assert.Equal("PcCdProxy", TIpcSourceProxy.TypesOf("PcCd", ""));
    }

    private static byte[] TaggedArray(byte[] key, byte[] payload)
    {
        var length = 4 + 0x14 + payload.Length;
        var data = new byte[length];
        BitConverter.TryWriteBytes(data.AsSpan(0), length ^ 0x42544147);
        key.CopyTo(data, 4);
        BitConverter.TryWriteBytes(data.AsSpan(0x14), payload.Length);
        payload.CopyTo(data, 0x18);
        return data;
    }

    [Fact]
    public void TaggedArray_Find_und_Release()
    {
        var tags = new TBeoTaggedArray();
        tags.Update(TaggedArray(TPcNetMusicProxy.InfoTagKey, [1, 0, 0, 0, 9]));
        var p = tags.Find(TPcNetMusicProxy.InfoTagKey, 5);
        Assert.Equal(0x18, p);
        Assert.Throws<EBeoException>(() => tags.Clear()); // locked
        tags.Release(ref p);
        Assert.Null(p);
        tags.Clear();
        Assert.Null(tags.Data);
    }

    [Fact]
    public void TaggedArray_zu_kleiner_Eintrag_wird_freigegeben()
    {
        var tags = new TBeoTaggedArray();
        tags.Update(TaggedArray(TPcNetMusicProxy.InfoTagKey, [1, 2, 3]));
        Assert.Null(tags.Find(TPcNetMusicProxy.InfoTagKey, 0x82D));
        tags.Clear(); // no longer locked
    }

    [Fact]
    public void TaggedArray_ungueltiger_Inhalt() =>
        Assert.Throws<EBeoException>(() => new TBeoTaggedArray().Update(new byte[8]));

    [Theory]
    [InlineData(1, 0, 2)]
    [InlineData(2, 0, 7)]
    [InlineData(3, 0, 0)]
    [InlineData(0, 2, 5)]
    [InlineData(0, 1, 3)]
    [InlineData(4, -1, 3)]
    public void SenderFromActivator(int activator, int audioVideoIdent, int expected) =>
        Assert.Equal(expected, TMlSourceProxy.SenderOf(activator, () => audioVideoIdent));

    [Theory]
    [InlineData(0x00, "Digit")]
    [InlineData(0x09, "Digit")]
    [InlineData(0x0A, null)]
    [InlineData(0x1E, "StepUp")]
    [InlineData(0x20, "Track")]
    [InlineData(0x35, "Play")]
    [InlineData(0xC1, "Random")]
    [InlineData(0xC3, "Repeat")]
    [InlineData(0xD9, "ControlRed")]
    [InlineData(0x70, "Continue")]
    [InlineData(0x74, null)]
    [InlineData(0x79, "Continue")]
    [InlineData(0x7E, "Release")]
    [InlineData(0x7F, "Exit")]
    public void Bedienbefehl_Zuordnung(byte cmd, string? expected) =>
        Assert.Equal(expected, TMlSourceProxy.IrCommandName(cmd));

    [Theory]
    [InlineData(0, -1)]
    [InlineData(1, -1)]
    [InlineData(2, 4)]
    [InlineData(3, 8)]
    [InlineData(4, 5)]
    [InlineData(5, 6)]
    [InlineData(6, 7)]
    [InlineData(7, 4)]
    [InlineData(0xFF, -1)]
    public void Navigator_Videokennung(byte value, int expected) =>
        Assert.Equal(expected, TPcNavigatorProxy.VideoIdentOf(value));

    [Theory]
    [InlineData(0, 2)]
    [InlineData(1, 1)]
    [InlineData(2, 0)]
    [InlineData(3, 3)]
    [InlineData(4, 4)]
    [InlineData(5, 2)]
    public void InfoTag_Art(byte value, byte expected) =>
        Assert.Equal(expected, TPcNetMusicProxy.InfoMode(value));

    [Fact]
    public void InfoTag_Kopf_und_Texte()
    {
        var d = new byte[0x82D];
        BitConverter.TryWriteBytes(d.AsSpan(0x614), (ushort)0x1234);
        BitConverter.TryWriteBytes(d.AsSpan(0x618), (ushort)0x5678);
        BitConverter.TryWriteBytes(d.AsSpan(0x61C), (ushort)0x9ABC);
        BitConverter.TryWriteBytes(d.AsSpan(0x620), (ushort)0xDEF0);
        d[0x824] = 0x11;
        d[0x828] = 2;
        d[0x304] = 3;
        "ABC"u8.CopyTo(d.AsSpan(0x305));
        d[0x724] = 1;
        d[0x725] = (byte)'Z';
        Assert.Equal(new byte[] { 0, 0x12, 0x34, 0, 0x7A, 0x11, 0x56, 0x78, 0xDE, 0xF0, 0x9A, 0xBC },
            TPcNetMusicProxy.InfoHeader(d, 0, 0x7A));
        Assert.Equal(["ABC", "", "", "", "", "Z"], TPcNetMusicProxy.InfoTexts(d, 0));
    }
}
