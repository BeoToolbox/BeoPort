using Microsoft.Win32;
using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit PcPc, class TPcPc (TMlSource, VMT 0x41fcc98, constructor 0x41fcdec, size 0x4B4) – the source "PC":
/// the computer's audio via the box. Device is the PC device "PC" (TPCsources +0x94, TPCsoundDevice); its
/// status event (+0x90) goes to the status handler, the key event (+0x98) to KeyToCommand. The constructor does not
/// connect control events (they remain empty stubs).
/// </summary>
public sealed class TPcPc : TMlSource
{
    // +0x4B0 (name not confirmed in the original): IpcOpen clears, GetDeviceStatus sets; never read.
    private bool statusRead { get; set; }

    public TPcPc(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post, "PcPc", ";PcPc")
    {
        var p = P;
        p.OnStatus += _ => Post(DeviceStatusChange);
        p.OnKey += (_, _, key, _, _) => Post(() => KeyToCommand(key));
        Admin.Invoke(() => Admin.BOaudio.SetSoundSwSource((byte)SoundSwSource.PcInput));
    }

    private TPCsoundDevice P => Admin.PCsources.Sound;

    /// <summary>0x41fd1cc (name not confirmed in the original): registry "MixSound" (read anew on every call).</summary>
    private static int ReadMixSound() => Beoutils.RegReadInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "MixSound", 0);

    /// <summary>
    /// VMT +0x54, 0x41fcefc "Open": a synchronous call gets a result immediately (12 bytes; original: stack contents,
    /// here 0) and the same message goes asynchronously to itself. Otherwise TMlSource.IpcOpen; with MixSound afterwards
    /// select the PC device locally (activator 3).
    /// </summary>
    protected override void IpcOpen(TBeoIpcMessage message)
    {
        statusRead = false;
        if (!TBeoIpcClient.IsNotCall(message))
        {
            Result(message, new byte[12]);
            Client.Send(Client.Id, message.Name, message.Data);
            return;
        }
        base.IpcOpen(message);
        if (ReadMixSound() != 0)
        {
            var p = P;
            Admin.Invoke(() => p.ActivateLocallySelected(3));
        }
    }

    /// <summary>
    /// VMT +0x58, 0x41fcf80 "Close": with MixSound and data+4 ≠ 0 the source stays open (only result 0); otherwise without
    /// blanking (+0x2F2 = 1) TMlSource.IpcClose.
    /// </summary>
    protected override void IpcClose(TBeoIpcMessage message)
    {
        if (CloseLocked)
            return;
        if (message.Data.Length >= 8 && ReadMixSound() != 0 && BitConverter.ToInt32(message.Data, 4) != 0)
        {
            Result(message, Ints(0));
            return;
        }
        BlankActive = true;
        base.IpcClose(message);
    }

    /// <summary>+0xCC, 0x41fd21c.</summary>
    protected override int GetType12Bits() => 0xFF;

    /// <summary>+0xD0, 0x41fd19c.</summary>
    protected override bool DevicePresent() => Admin.PCsources is not null && P is not null;

    /// <summary>+0xD4, 0x41fd148: PC device locally selected or distributed.</summary>
    protected override int GetDeviceActive() => P.LocallySelected || P.Distributing ? 1 : 0;

    /// <summary>+0xD8, 0x41fd180.</summary>
    protected override int GetDeviceActivator() => P.Activator;

    /// <summary>+0xDC, 0x41fd17c.</summary>
    protected override int GetDevicePosition() => -1;

    /// <summary>+0xE0, 0x41fcfe0: only FVideoMode 0 (status remains).</summary>
    protected override void GetDeviceStatus()
    {
        statusRead = true;
        FVideoMode = 0;
    }

    /// <summary>
    /// +0xE4, 0x41fcff0 "SetDeviceActive: ": deselect PC device (+0x7C(1)) or select locally (+0x78(3)). With MixSound = 1
    /// SoundSw 1 beforehand (when selecting) and afterwards restore the old SoundSw source. Exceptions swallowed.
    /// </summary>
    protected override void SetDeviceActive(int value)
    {
        Beoutils.DWriteLn("SetDeviceActive: " + value);
        try
        {
            var p = P;
            var audio = Admin.BOaudio;
            if (ReadMixSound() == 1)
            {
                Admin.Invoke(() =>
                {
                    if (value == 1)
                        audio.SetSoundSwSource((byte)SoundSwSource.PcInput);
                    var source = audio.SoundSwSource;
                    if (value == 0)
                        p.DeactivateLocallySelected(true);
                    else
                        p.ActivateLocallySelected(3);
                    audio.SetSoundSwSource(source);
                });
            }
            else
            {
                Admin.Invoke(() =>
                {
                    if (value == 0)
                        p.DeactivateLocallySelected(true);
                    else
                        p.ActivateLocallySelected(3);
                });
            }
        }
        catch (Exception)
        {
            // swallowed as in the original
        }
    }

    /// <summary>+0xE8, 0x41fd144: empty.</summary>
    protected override void SetDevicePosition(int value)
    {
    }

    /// <summary>+0xEC, 0x41fd224.</summary>
    protected override int GetAVflag() => 0;

    /// <summary>+0xF0, 0x41fd228.</summary>
    protected override int IsVideoSource() => 0;
}