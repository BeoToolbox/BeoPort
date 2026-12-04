namespace BeoIpcML;

/// <summary>
/// Original: unit IpcSystem, class TIpcSystem (VMT 0x41f1dcc, parent TCustomNode) – participant "System" of type
/// "System".
/// </summary>
public abstract class TIpcSystem : TCustomNode
{
    /// <summary>Constructor 0x41f1ecc: version (0, 4, 1), name and type "System", commands. Further fields are set by TSystem.</summary>
    protected TIpcSystem(TBeoIpc ipc)
        : base(ipc)
    {
        SetVersion(0, 4, 1);
        Client.ClientName = "System";
        Client.ClientTypes = "System";
        AddCommand("BeforeOpen", IpcBeforeOpen);
        AddCommand("BeforeClose", IpcBeforeClose);
        AddCommand("AllStandby", IpcAllStandby);
        AddCommand("Timer", IpcTimer);
        AddCommand("Option", IpcOption);
        AddCommand("Sound", IpcSound);
        // "TrebelDown" (sic) as in the original.
        foreach (var name in (string[])["VolumeDown", "VolumeUp", "BassDown", "BassUp", "TrebelDown", "TrebleUp",
            "BalanceLeft", "BalanceRight", "Loudness", "MuteSpeaker", "MuteHeadphone", "SaveSound", "RestoreSound"])
            AddCommand(name, IpcSoundControl);
        AddCommand("DebugMasterLinkReceive", IpcDebugMasterLinkReceive);
        AddCommand("DebugMasterLinkTransmit", IpcDebugMasterLinkTransmit);
    }

    // ---- Events ----

    /// <summary>OnBeforeOpen (+0x90), OnBeforeClose (+0x98): (Sender, data, reply buffer).</summary>
    public Action<TIpcSystem, byte[], byte[]>? OnBeforeOpen { get; set; }

    public Action<TIpcSystem, byte[], byte[]>? OnBeforeClose { get; set; }

    /// <summary>OnAllStandby (+0xA0).</summary>
    public Action<TIpcSystem>? OnAllStandby { get; set; }

    /// <summary>OnSound (+0xA8), OnTimer (+0xB0), OnOption (+0xB8): (Sender, data).</summary>
    public Action<TIpcSystem, byte[]>? OnSound { get; set; }

    public Action<TIpcSystem, byte[]>? OnTimer { get; set; }

    public Action<TIpcSystem, byte[]>? OnOption { get; set; }

    /// <summary>Sound commands (+0xC0 … +0x120): (Sender, d0, d1).</summary>
    public Action<TIpcSystem, int, int>? OnVolumeUp { get; set; }

    public Action<TIpcSystem, int, int>? OnVolumeDown { get; set; }

    public Action<TIpcSystem, int, int>? OnBassUp { get; set; }

    public Action<TIpcSystem, int, int>? OnBassDown { get; set; }

    public Action<TIpcSystem, int, int>? OnTrebleUp { get; set; }

    public Action<TIpcSystem, int, int>? OnTrebelDown { get; set; }

    public Action<TIpcSystem, int, int>? OnBalanceLeft { get; set; }

    public Action<TIpcSystem, int, int>? OnBalanceRight { get; set; }

    public Action<TIpcSystem, int, int>? OnLoudness { get; set; }

    public Action<TIpcSystem, int, int>? OnMuteSpeaker { get; set; }

    public Action<TIpcSystem, int, int>? OnMuteHeadphone { get; set; }

    public Action<TIpcSystem, int, int>? OnSaveSound { get; set; }

    public Action<TIpcSystem, int, int>? OnRestoreSound { get; set; }

    // ---- Fields ----

    /// <summary>Field +0x128: system open.</summary>
    private bool open;

    /// <summary>Option (+0x12C, 9 dwords; [0] = −1 means invalid, then it is not reported).</summary>
    protected int[] Option { get; } = new int[9];

    /// <summary>Sound (+0x150, 9 Dwords: Volume, Bass, Treble, Balance, Loudness, Speaker, Headphone, …).</summary>
    protected int[] Sound { get; } = new int[9];

    /// <summary>Timer (+0x174).</summary>
    protected int Timer { get; set; }

    /// <summary>DebugMasterLink EnableCount (+0x178).</summary>
    protected int DebugMasterLinkCount { get; set; }

    /// <summary>VMT +0x34, 0x41f22cc.</summary>
    public override bool IsOpen => open;

    /// <summary>VMT +0x3C, 0x41f28f4: base (version, OnCreate), then open.</summary>
    protected override void ClientOpened()
    {
        base.ClientOpened();
        OpenNode();
    }

    /// <summary>VMT +0x44, 0x41f2908: report Option, Sound, Timer, DebugMasterLink; open; base (Active = 1, OnOpen to all).</summary>
    protected override void DoOpen()
    {
        UpdateOption();
        UpdateSound();
        UpdateTimer();
        UpdateDebugMasterLink();
        open = true;
        base.DoOpen();
    }

    /// <summary>VMT +0x48, 0x41f2944: closed; base (Active = 0, OnClose to all).</summary>
    protected override void DoClose()
    {
        open = false;
        base.DoClose();
    }

    // ---- Commands ----

    /// <summary>
    /// VMT +0x90, 0x41f2954 "BeforeOpen": data ≥ 0x1D → reply buffer 0x24 bytes with 1 at +0x1D, event,
    /// OnBeforeOpen (0x21 bytes) to all and as result. Assumption: bytes 0..0x1C (original: stack content) are 0.
    /// </summary>
    protected virtual void IpcBeforeOpen(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length < 0x1D)
            return;
        Log("BeforeOpen");
        var reply = new byte[0x24];
        BitConverter.TryWriteBytes(reply.AsSpan(0x1D), 1);
        OnBeforeOpen?.Invoke(this, message.Data, reply);
        Notify("OnBeforeOpen", reply[..0x21]);
        Result(message, reply[..0x21]);
    }

    /// <summary>
    /// VMT +0x94, 0x41f2a00 "BeforeClose": data ≥ 12 → reply buffer 0x10 bytes with 1 at +0xC, event,
    /// OnBeforeClose to all and as result. Assumption: bytes 0..0xB are 0.
    /// </summary>
    protected virtual void IpcBeforeClose(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length < 12)
            return;
        Log("BeforeClose");
        var reply = new byte[0x10];
        BitConverter.TryWriteBytes(reply.AsSpan(0xC), 1);
        OnBeforeClose?.Invoke(this, message.Data, reply);
        Notify("OnBeforeClose", reply);
        Result(message, reply);
    }

    /// <summary>VMT +0x98, 0x41f2aac "AllStandby": event, then "Close" without data to all participants of type "Source".</summary>
    protected virtual void IpcAllStandby(TBeoIpcMessage message)
    {
        Log(message);
        Log("AllStandby");
        OnAllStandby?.Invoke(this);
        Client.SendAll([Ipc.NameId("Source")], Ipc.NameId("Close"), []);
    }

    /// <summary>VMT +0x9C, 0x41f2b44 "Timer": data ≥ 4 → event; result Timer.</summary>
    protected virtual void IpcTimer(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length < 4)
            return;
        OnTimer?.Invoke(this, message.Data);
        Result(message, Ints(Timer));
    }

    /// <summary>VMT +0xA0, 0x41f2b84 "Option": data ≥ 0x24 → event; result Option.</summary>
    protected virtual void IpcOption(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length < 0x24)
            return;
        OnOption?.Invoke(this, message.Data);
        Result(message, Ints(Option));
    }

    /// <summary>VMT +0xA4, 0x41f2bc4 "Sound": data ≥ 0x24 → event; result Sound.</summary>
    protected virtual void IpcSound(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length < 0x24)
            return;
        OnSound?.Invoke(this, message.Data);
        Result(message, Ints(Sound));
    }

    /// <summary>
    /// VMT +0xA8, 0x41f2c04: sound command (data ≥ 8: d0 sender, d1 extra). Log, then the event for the command name.
    /// No reply.
    /// </summary>
    protected virtual void IpcSoundControl(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length < 8)
            return;
        var d0 = BitConverter.ToInt32(message.Data, 0);
        var d1 = BitConverter.ToInt32(message.Data, 4);
        LogFmt("{0}\n  Sender: {1}; Extra: {2}", Ipc.IdToName(message.Name), d0, d1);
        Action<TIpcSystem, int, int>? handler = null;
        foreach (var (name, candidate) in (ReadOnlySpan<(string, Action<TIpcSystem, int, int>?)>)[
            ("VolumeUp", OnVolumeUp), ("VolumeDown", OnVolumeDown), ("BassUp", OnBassUp), ("BassDown", OnBassDown),
            ("TrebleUp", OnTrebleUp), ("TrebelDown", OnTrebelDown), ("BalanceLeft", OnBalanceLeft),
            ("BalanceRight", OnBalanceRight), ("Loudness", OnLoudness), ("MuteSpeaker", OnMuteSpeaker),
            ("MuteHeadphone", OnMuteHeadphone), ("SaveSound", OnSaveSound), ("RestoreSound", OnRestoreSound)])
        {
            if (message.Name == Ipc.NameId(name))
            {
                handler = candidate;
                break;
            }
        }
        handler?.Invoke(this, d0, d1);
    }

    /// <summary>VMT +0xAC, 0x41f30cc "DebugMasterLinkReceive": d0 = 1 → counter +1, otherwise −1; report.</summary>
    protected virtual void IpcDebugMasterLinkReceive(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length < 4)
            return;
        if (BitConverter.ToInt32(message.Data) == 1)
            DebugMasterLinkCount++;
        else
            DebugMasterLinkCount--;
        UpdateDebugMasterLink();
    }

    /// <summary>VMT +0xB0, 0x41f30f8 "DebugMasterLinkTransmit": log only (telegram from +0xC).</summary>
    protected virtual void IpcDebugMasterLinkTransmit(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length < 0x0D)
            return;
        var telegram = string.Concat(message.Data.Skip(0xC).Select(b => $" ${b:x}"));
        LogFmt("MasterLinkTransmit\n  ToML: {0}; ToPC: {1}; Size: {2}; Telegram:{3}", BitConverter.ToInt32(message.Data, 0),
            BitConverter.ToInt32(message.Data, 4), BitConverter.ToInt32(message.Data, 8), telegram);
    }

    // ---- Report properties ----

    /// <summary>
    /// VMT +0xB4, 0x41f244c "UpdateOption": Option[0] = −1 → do not report (data invalid), otherwise set "Option" and
    /// OnOption to all.
    /// </summary>
    protected virtual void UpdateOption()
    {
        Log("UpdateOption");
        var text = string.Join(", ", Option);
        if (Option[0] == -1)
        {
            Console.WriteLine("UpdateOption: We are NOT sending IpcOnOption - data is NOT valid: " + text);
            return;
        }
        SetPropNotify("Option", Ints(Option), "OnOption");
        Console.WriteLine("UpdateOption: We ARE sending IpcOnOption - data IS valid: " + text);
    }

    /// <summary>VMT +0xB8, 0x41f2644 "UpdateSound": set "Sound", OnSound to all.</summary>
    protected virtual void UpdateSound() => SetPropNotify("Sound", Ints(Sound), "OnSound");

    /// <summary>VMT +0xBC, 0x41f2798: set "Sound", OnSoundReset to all.</summary>
    protected virtual void UpdateSoundReset() => SetPropNotify("Sound", Ints(Sound), "OnSoundReset");

    /// <summary>VMT +0xC0, 0x41f22d4: "Timer", OnTimer.</summary>
    protected virtual void UpdateTimer() => SetPropNotify("Timer", Ints(Timer), "OnTimer");

    /// <summary>VMT +0xC4, 0x41f2380: "DebugMasterLink", OnDebugMasterLink.</summary>
    protected virtual void UpdateDebugMasterLink() => SetPropNotify("DebugMasterLink", Ints(DebugMasterLinkCount), "OnDebugMasterLink");

    /// <summary>
    /// VMT +0xC8, 0x41f3218: received Master Link telegram to all of type "DebugMasterLink" (open and counter ≠ 0):
    /// [0] = <paramref name="value"/>, [4] = length, from 8 the bytes.
    /// </summary>
    public virtual void DebugMasterLinkReceived(byte value, byte[] telegram)
    {
        if (!IsOpen || DebugMasterLinkCount == 0)
            return;
        var buffer = new byte[telegram.Length + 9];
        buffer[0] = value;
        BitConverter.TryWriteBytes(buffer.AsSpan(4), telegram.Length);
        telegram.CopyTo(buffer, 8);
        Client.SendAll([Ipc.NameId("DebugMasterLink")], Ipc.NameId("OnDebugMasterLinkReceive"), buffer);
    }
}
