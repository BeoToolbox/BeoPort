using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit MlTv, class TMlTv (TMlSource, VMT 0x41fb528, constructor 0x41fb67c). Device TMLtvDevice
/// (TMLcentralSources +0xC0); connected are StepUp, StepDown and Key.
/// </summary>
public sealed class TMlTv : TMlSource
{
    public TMlTv(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post, "MlTv", ";MlTv")
    {
        var g = G ?? throw new InvalidOperationException("Gerät fehlt (SystemConfiguration 2); Original: Zugriffsverletzung im Konstruktor.");
        g.OnStatusChange += _ => Post(DeviceStatusChange);
        StepUpEvent = () => Admin.Invoke(g.StepUp);
        StepDownEvent = () => Admin.Invoke(g.StepDown);
        KeyEvent = key => Admin.Invoke(() => g.SendKey(key));
    }

    private TMLtvDevice? G => Admin.CentralSources.Tv;

    protected override int GetType12Bits() => MlDevice.Type12Bits(G);

    protected override bool DevicePresent() => G is not null;

    protected override int GetDeviceActive() => MlDevice.Active(G);

    protected override int GetDeviceActivator() => G?.Activator ?? 0;

    protected override void SetDeviceActive(int value) => MlDevice.SetActive(Admin, G, value);

    protected override int GetDevicePosition() => G?.LastDigit ?? 0;

    /// <summary>
    /// +0xE0, 0x41fb7d4: Position, Activity, Blanking; if there is a video link status (TMLcentralSources +0x44),
    /// "MlTvLinkFrequency" (4 bytes) to AdvancedConfigIpc; Type12 = Bits; FVideoMode 1 as long as system "ListenIn" = 0.
    /// </summary>
    protected override void GetDeviceStatus()
    {
        var g = G!;
        SetStatus(Position, MlDevice.Pos(g.StatusPosition));
        SetStatus(Activity, g.StatusActivity);
        SetStatus(Blanking, g.Field63 ? 1 : 0);
        var link = Admin.CentralSources.VideoLinkStatus;
        if (link != 0)
            SendTo("AdvancedConfigIpc", "MlTvLinkFrequency", Ints(link));
        Type12 = MlDevice.Type12Bits(g);
        if (BitConverter.ToInt32(GetProperty("System", "ListenIn", 4)) == 0)
            FVideoMode = 1;
    }

    /// <summary>+0xE8 "SetDevicePosition".</summary>
    protected override void SetDevicePosition(int value)
    {
        Beoutils.DWriteLn("SetDevicePosition");
        MlDevice.Number(Admin, G, value);
    }

    protected override int GetAVflag() => 0;

    protected override int IsVideoSource() => 1;

    /// <summary>+0xF4, 0x41fba78: Bits ≠ 3 → SetType12 and MixSound; otherwise switch type 1 ↔ 2.</summary>
    protected override void SetType12(int mode)
    {
        if (MlDevice.Type12Bits(G) != 3)
        {
            MlDevice.SetType12(Admin, G, mode);
            ApplyMixSound();
        }
        else
        {
            ToggleAudioType();
        }
    }
}