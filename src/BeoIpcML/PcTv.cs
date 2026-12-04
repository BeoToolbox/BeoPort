using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit PcTv, class TPcTv (TMlSource, VMT 0x41fbc5c, constructor 0x41fbdb0, size 0x4C0) – the TV picture
/// on the PC (only created with LocalTVavailable). Device is the PC device "TV" (TPCsources +0x9C, TPCtvDevice). The
/// picture control runs via commands to the participant "Video"; the state (+0x4B8) follows locally selected (L) and
/// distributed (D) of the PC device.
/// </summary>
public sealed class TPcTv : TMlSource
{
    private readonly TTimer timer;   // +0x4BC
    private int position;            // +0x4B4
    private byte state;              // +0x4B8 (0 … 3)

    public TPcTv(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post, "PcTv", ";PcTv")
    {
        var p = P ?? throw new InvalidOperationException("PC-Gerät TV fehlt (LocalTVavailable aus).");
        StepUpEvent = () => SendTo("Video", "StepUp", []);       // 0x41fc018
        StepDownEvent = () => SendTo("Video", "StepDown", []);   // 0x41fc070
        Event488 = () => Admin.Invoke(p.Deblank);
        p.OnStatus += _ => Post(DeviceStatusChange);
        p.OnKey += (_, _, key, _, _) => Post(() => KeyToCommand(key));
        AddCommand("Position", IpcPosition);
        AddCommand("OnBeforeOpen", IpcOnBeforeOpen);
        AddCommand("OnBeforeClose", IpcOnBeforeClose);
        AddCommand("Minimize", IpcMinimize);
        Array.Clear(Display);
        timer = new TTimer { Enabled = false };
        timer.Interval = 1000;
        timer.OnTimer = () => post(TimerEvent);
    }

    private TPCtvDevice? P => Admin.PCsources.Tv;

    // L/D of the PC device (+0x46 locally selected, +0x45 distributed).
    private bool L => P!.LocallySelected;

    private bool D => P!.Distributing;

    /// <summary>VMT +0x48, 0x41fcaa4: TvState, then TMlSource.DoClose.</summary>
    protected override void DoClose()
    {
        TvState();
        base.DoClose();
    }

    /// <summary>
    /// VMT +0x54, 0x41fc38c "Open": redirect a synchronous call to itself as in PcPc; otherwise TMlSource.IpcOpen, in
    /// state 2 select the PC device locally, blanking −1.
    /// </summary>
    protected override void IpcOpen(TBeoIpcMessage message)
    {
        if (!TBeoIpcClient.IsNotCall(message))
        {
            Result(message, new byte[12]);
            Client.Send(Client.Id, message.Name, message.Data);
            return;
        }
        base.IpcOpen(message);
        if (state == 2)
        {
            var p = P!;
            Admin.Invoke(() => p.ActivateLocallySelected(3));
        }
        SetStatus(Blanking, -1);
    }

    /// <summary>+0xCC, 0x41fcc04.</summary>
    protected override int GetType12Bits() => 0xFF;

    /// <summary>+0xD0, 0x41fc35c.</summary>
    protected override bool DevicePresent() => P is not null;

    /// <summary>+0xD4, 0x41fc31c: 0x41da568 (L or D).</summary>
    protected override int GetDeviceActive() => P is { IsActive: true } ? 1 : 0;

    /// <summary>+0xD8, 0x41fc33c.</summary>
    protected override int GetDeviceActivator() => P!.Activator;

    /// <summary>+0xDC, 0x41fc358.</summary>
    protected override int GetDevicePosition() => -1;

    /// <summary>+0xE0, 0x41fbff8: position from +0x4B4, FVideoMode 2, TvState.</summary>
    protected override void GetDeviceStatus()
    {
        SetStatus(Position, position);
        FVideoMode = 2;
        TvState();
    }

    /// <summary>+0xE4, 0x41fc24c: 0 → deselect PC device (+0x7C(1)), otherwise select locally (+0x78(3)); exceptions swallowed.</summary>
    protected override void SetDeviceActive(int value)
    {
        try
        {
            var p = P!;
            if (value == 0)
                Admin.Invoke(() => p.DeactivateLocallySelected(true));
            else
                Admin.Invoke(() => p.ActivateLocallySelected(3));
        }
        catch (Exception)
        {
            // swallowed as in the original
        }
    }

    /// <summary>+0xE8, 0x41fc2ac: "Ciffer" to Video, 16 bytes {0, name number Video, number, 0}.</summary>
    protected override void SetDevicePosition(int value) =>
        SendTo("Video", "Ciffer", Ints(0, Ipc.NameId("Video"), value, 0));

    protected override int GetAVflag() => 0;

    protected override int IsVideoSource() => 1;

    /// <summary>+0xF8, 0x41fc0cc: "Play" to Video (without check).</summary>
    protected override void IpcPlay(TBeoIpcMessage message) => SendTo("Video", "Play", []);

    /// <summary>+0xFC, 0x41fc124: "Stop" to Video.</summary>
    protected override void IpcStop(TBeoIpcMessage message) => SendTo("Video", "Stop", []);

    /// <summary>Command "Position" (0x41fc17c): from 16 bytes on, take over position (+8) and report status.</summary>
    private void IpcPosition(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length < 16)
            return;
        position = BitConverter.ToInt32(message.Data, 8);
        int[] values = [position, -1, -1, 1, -1, -1, -1, -1];
        for (var i = 0; i < values.Length; i++)
            SetStatus(i, values[i]);
        Array.Clear(Status, 0x20, 0x100);
        LastPosition = position;
        UpdateStatus();
    }

    /// <summary>Command "Minimize" (0x41fc1f0).</summary>
    private void IpcMinimize(TBeoIpcMessage message)
    {
        Log(message);
        SendTo("Video", "Minimize", []);
    }

    /// <summary>
    /// Command "OnBeforeClose" (0x41fcb04): own source without successor and PC device distributed → deselect (+0x7C(1)),
    /// DisplayMode 0.
    /// </summary>
    private void IpcOnBeforeClose(TBeoIpcMessage message)
    {
        Log(message);
        var d = message.Data;
        if (d.Length < 16 || BitConverter.ToInt32(d, 0) != Client.Id || BitConverter.ToInt32(d, 8) != 0 || !D)
            return;
        var p = P!;
        Admin.Invoke(() => p.DeactivateLocallySelected(true));
        OpenKind = 0;
        DisplayMode();
    }

    /// <summary>
    /// Command "OnBeforeOpen" (0x41fcb5c): own source, flag +0x1D = 1, activator ≠ 3 and PC device active → opening mode
    /// 1, select locally (3), deblank.
    /// </summary>
    private void IpcOnBeforeOpen(TBeoIpcMessage message)
    {
        Log(message);
        var d = message.Data;
        if (d.Length < 0x21 || BitConverter.ToInt32(d, 0x1D) != 1 || BitConverter.ToInt32(d, 0) != Client.Id
            || BitConverter.ToInt32(d, 4) == 3 || GetDeviceActive() == 0)
            return;
        OpenKind = 1;
        var p = P!;
        Admin.Invoke(() =>
        {
            p.ActivateLocallySelected(3);
            p.Deblank();
        });
    }

    /// <summary>Timer +0x4BC (0x41fcbe4): off, picture bright without timer.</summary>
    private void TimerEvent()
    {
        timer.Enabled = false;
        PictureBlank(false, 0);
    }

    /// <summary>0x41fc8ec (name not confirmed in the original): set system property "Distributing" under IPC lock (5000 ms).</summary>
    private void SetDistributing(bool value)
    {
        if (!Ipc.Lock(5000))
            return;
        try
        {
            SetPropNotify(Ipc.NameId("System"), Ipc.NameId("Distributing"), Ipc.NameId("OnDistributing"), Ints(value ? 1 : 0));
        }
        finally
        {
            Ipc.Unlock();
        }
    }

    /// <summary>0x41fc9d8 (name not confirmed in the original): "Distributing" (1 byte) to Video.</summary>
    private void VideoDistributing(bool value) => SendTo("Video", "Distributing", [(byte)(value ? 1 : 0)]);

    /// <summary>0x41fca3c (name not confirmed in the original): "DisplayMode" {+0x308} to Video.</summary>
    private void DisplayMode() => SendTo("Video", "DisplayMode", Ints(OpenKind));

    /// <summary>0x41fcab8 (name not confirmed in the original): opening mode from the activator (1 → 2, 3 → 1, otherwise 0), DisplayMode.</summary>
    private void OpenKindFromActivator()
    {
        OpenKind = P!.Activator switch
        {
            1 => 2,
            3 => 1,
            _ => 0,
        };
        DisplayMode();
    }

    private void Deblank()
    {
        var p = P!;
        Admin.Invoke(p.Deblank);
    }

    /// <summary>0x41fc410 (name not confirmed in the original): state machine by L/D of the PC device.</summary>
    private void TvState()
    {
        var l = L;
        var d = D;
        switch (state)
        {
            case 0:
                if (l && !d)
                {
                    FVideoMode = 2;
                    OpenKindFromActivator();
                    NextOpenKind = OpenKind;
                    timer.Enabled = true;
                    Deblank();
                    state = 1;
                }
                if (!l && d)
                {
                    VideoDistributing(true);
                    SetDistributing(true);
                    FVideoMode = 2;
                    OpenKind = 0;
                    NextOpenKind = 0;
                    PictureBlank(false, 0);
                    Deblank();
                    state = 2;
                }
                if (l && d)
                {
                    SetDistributing(true);
                    FVideoMode = 2;
                    NextOpenKind = 0;
                    PictureBlank(false, 0);
                    Deblank();
                    state = 2;
                }
                if (!l && !d)
                {
                    FVideoMode = 0;
                    OpenKind = 0;
                    state = 0;
                }
                break;
            case 1:
                if (!l && !d)
                {
                    if (Admin.MLsystem.IsConf1or6WithoutOptionsProgramming())
                        SendTo("Video", "ShutDown", []);
                    state = 0;
                }
                if (l && !d)
                    OpenKindFromActivator();
                if (l && d)
                {
                    SetDistributing(true);
                    state = 3;
                    Deblank();
                }
                break;
            case 2:
                if (!l && !d)
                {
                    SetDistributing(false);
                    OpenKind = 0;
                    FVideoMode = 0;
                    SendTo("Video", "ShutDown", []);
                    state = 0;
                }
                if (l && d)
                {
                    state = 3;
                    FVideoMode = 2;
                    OpenKindFromActivator();
                    PictureBlank(false, 0);
                    Deblank();
                }
                break;
            case 3:
                if (!l && d)
                {
                    OpenKind = 0;
                    DisplayMode();
                    PictureBlank(false, 0);
                    FVideoMode = 2;
                    state = 2;
                }
                if (l && !d)
                {
                    state = 1;
                    PictureBlank(false, 0);
                    SetDistributing(false);
                    Deblank();
                }
                if (!l && !d)
                    state = 0;
                break;
        }
    }
}