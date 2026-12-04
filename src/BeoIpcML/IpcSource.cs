namespace BeoIpcML;

/// <summary>Event OnHide (Sender, Data, var value).</summary>
public delegate void TIpcSourceHideEvent(TIpcSource sender, byte[] data, ref int value);

/// <summary>
/// Original: unit IpcSource, class TIpcSource (VMT 0x41efd3c, parent TCustomNode) – participant of type "Source".
/// BeoPlayer selects a source with "Open" and closes it with "Close".
/// </summary>
public abstract class TIpcSource : TCustomNode
{
    /// <summary>
    /// Constructor 0x41efe3c: Open data (−1, 0, 0), version (0, 4, 1), type "Source", commands.
    /// Seam of the rebuild: <paramref name="clientName"/> and the further types (appended to "Source") are set in the
    /// original by the constructors of the derived classes.
    /// </summary>
    protected TIpcSource(TBeoIpc ipc, string clientName, string clientTypes)
        : base(ipc)
    {
        BitConverter.TryWriteBytes(OpenData, -1);
        SetVersion(0, 4, 1);
        Client.ClientTypes = "Source" + clientTypes;
        Client.ClientName = clientName;
        AddCommand("Picture", IpcPicture);
        AddCommand("Display", IpcDisplay);
        AddCommand("Video", IpcVideo);
        AddCommand("Audio", IpcAudio);
        AddCommand("Reactivate", IpcReactivate);
        AddCommand("Hide", IpcHide);
        foreach (var name in (string[])["StepUp", "StepDown", "Wind", "Rewind", "Go", "Play", "Pause", "Stop", "Digit",
            "ControlYellow", "ControlGreen", "ControlBlue", "ControlRed", "Track", "Repeat", "Menu", "Exit", "Language",
            "Random", "Repeat", "Record"])
            AddCommand(name, IpcControl);
        AddCommand("PlayFile", IpcPlayFile);
        AddCommand("DebugLowSpeed", IpcDebugLowSpeed);
    }

    // ---- Events ----

    /// <summary>OnPicture (+0x90), OnDisplay (+0x98), OnVideo (+0xA0), OnAudio (+0xA8): (Sender, data).</summary>
    public Action<TIpcSource, byte[]>? OnPicture { get; set; }

    public Action<TIpcSource, byte[]>? OnDisplay { get; set; }

    public Action<TIpcSource, byte[]>? OnVideo { get; set; }

    public Action<TIpcSource, byte[]>? OnAudio { get; set; }

    /// <summary>OnReactivate (+0xB0): (Sender, first dword, data).</summary>
    public Action<TIpcSource, int, byte[]>? OnReactivate { get; set; }

    /// <summary>OnHide (+0xB8).</summary>
    public TIpcSourceHideEvent? OnHide { get; set; }

    /// <summary>Control commands (+0xC0 … +0x170): (Sender, d0, d2, d3).</summary>
    public Action<TIpcSource, int, int, int>? OnStepUp { get; set; }

    public Action<TIpcSource, int, int, int>? OnStepDown { get; set; }

    public Action<TIpcSource, int, int, int>? OnWind { get; set; }

    public Action<TIpcSource, int, int, int>? OnRewind { get; set; }

    public Action<TIpcSource, int, int, int>? OnGo { get; set; }

    public Action<TIpcSource, int, int, int>? OnPlay { get; set; }

    public Action<TIpcSource, int, int, int>? OnPause { get; set; }

    public Action<TIpcSource, int, int, int>? OnStop { get; set; }

    public Action<TIpcSource, int, int, int>? OnDigit { get; set; }

    public Action<TIpcSource, int, int, int>? OnShiftDigit { get; set; }

    public Action<TIpcSource, int, int, int>? OnControlYellow { get; set; }

    public Action<TIpcSource, int, int, int>? OnControlGreen { get; set; }

    public Action<TIpcSource, int, int, int>? OnControlBlue { get; set; }

    public Action<TIpcSource, int, int, int>? OnControlRed { get; set; }

    public Action<TIpcSource, int, int, int>? OnMenu { get; set; }

    public Action<TIpcSource, int, int, int>? OnExit { get; set; }

    public Action<TIpcSource, int, int, int>? OnLanguage { get; set; }

    public Action<TIpcSource, int, int, int>? OnRandom { get; set; }

    public Action<TIpcSource, int, int, int>? OnRecord { get; set; }

    public Action<TIpcSource, int, int, int>? OnTrack { get; set; }

    public Action<TIpcSource, int, int, int>? OnRepeat { get; set; }

    /// <summary>OnPlayFile (+0x158): (Sender, data).</summary>
    public Action<TIpcSource, byte[]>? OnPlayFile { get; set; }

    /// <summary>OnCommand (+0x160): (Client, message), before the event of the control command.</summary>
    public Action<TBeoIpcClient, TBeoIpcMessage>? OnCommand { get; set; }

    // ---- Fields ----

    /// <summary>
    /// Data of the property "StatusTag" (original: TBeoTaggedArray +0x178, data +4/length +8; the class does not belong
    /// to this group and is not rebuilt).
    /// </summary>
    protected byte[] StatusTag { get; set; } = [];

    /// <summary>Value of the property "Active" (field +0x17C).</summary>
    protected int Active { get; set; }

    /// <summary>Data of the last "Open" (field +0x180, 0x19 bytes; without data −1, 0, 0).</summary>
    protected byte[] OpenData { get; } = new byte[0x19];

    /// <summary>Data of the last "Close" (field +0x19C, 8 bytes; without data −1, 0).</summary>
    protected byte[] CloseData { get; } = new byte[8];

    /// <summary>Picture (+0x1A4): Contrast, Brightness, Color.</summary>
    protected int[] Picture { get; } = new int[3];

    /// <summary>Video (+0x1B0, 8 bytes).</summary>
    protected int[] Video { get; } = new int[2];

    /// <summary>Display (+0x1B8): Hidden, Window, Fullscreen.</summary>
    protected int[] Display { get; } = new int[3];

    /// <summary>Audio (+0x1C4): Type1, Type2.</summary>
    protected int[] Audio { get; } = new int[2];

    /// <summary>
    /// Status (+0x1CC, 0x120 bytes): Position, MediaPosition, Activity, Blanking, Tuning, RecordingSource,
    /// RecordingTarget, Random, Formatted (0x100 bytes text).
    /// </summary>
    protected byte[] Status { get; } = new byte[0x120];

    /// <summary>VMT +0x34, 0x41f036c: Active = 1.</summary>
    public override bool IsOpen => Active == 1;

    // ---- Opening and closing ----

    /// <summary>
    /// VMT +0x44, 0x41f08d8 ("Activate"): event OnOpen or Active := 1; "Active" silently; open → report Picture, Video,
    /// Display, Audio, Status and OnOpen (12 bytes, middle 1) to all. Then reset the Open data.
    /// Assumption: the unset fields of the OnOpen data (original: stack content) are 0.
    /// </summary>
    protected override void DoOpen()
    {
        Log("Activate");
        if (OnOpen is not null)
            OnOpen(this);
        else
            Active = 1;
        SetPropQuiet(Client.Id, Ipc.NameId("Active"), Ints(Active));
        if (Active == 1)
        {
            UpdatePicture();
            UpdateVideo();
            UpdateDisplay();
            UpdateAudio();
            UpdateStatus();
            Client.Send(0, Ipc.NameId("OnOpen"), Ints(0, 1, 0));
        }
        Array.Clear(OpenData);
        BitConverter.TryWriteBytes(OpenData, -1);
    }

    /// <summary>
    /// VMT +0x48, 0x41f09e4 ("Deactivate"): event OnClose or Active := 0; "Active" silently; closed → OnClose
    /// (4 bytes = 1) to all.
    /// </summary>
    protected override void DoClose()
    {
        Log("Deactivate");
        if (OnClose is not null)
            OnClose(this);
        else
            Active = 0;
        SetPropQuiet(Client.Id, Ipc.NameId("Active"), Ints(Active));
        if (Active == 0)
            Client.Send(0, Ipc.NameId("OnClose"), Ints(1));
    }

    /// <summary>
    /// VMT +0x54, 0x41f0c20 "Open": remember the Open data. Already open → event OnOpen, without call OnOpen
    /// {_, 1, _} to the sender. Otherwise base (DoOpen); if the source stays closed, OnOpen {_, 0, _} to the sender.
    /// Finally result (12 bytes) for synchronous calls. Assumption: unset fields 0.
    /// </summary>
    protected override void IpcOpen(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length >= 0x19)
        {
            message.Data.AsSpan(0, 0x19).CopyTo(OpenData);
        }
        else
        {
            Array.Clear(OpenData);
            BitConverter.TryWriteBytes(OpenData, -1);
        }

        int r;
        if (IsOpen)
        {
            OnOpen?.Invoke(this);
            r = IsOpen ? 1 : 0;
            if (TBeoIpcClient.IsNotCall(message))
                Reply(message, "OnOpen", Ints(0, r, 0));
        }
        else
        {
            base.IpcOpen(message);
            if (IsOpen)
            {
                r = 1;
            }
            else
            {
                r = 0;
                if (TBeoIpcClient.IsNotCall(message))
                    Reply(message, "OnOpen", Ints(0, 0, 0));
            }
        }
        Result(message, Ints(0, r, 0));
    }

    /// <summary>
    /// VMT +0x58, 0x41f0d44 "Close": remember the Close data. Already closed → event OnClose, without call OnClose (4 bytes,
    /// 1 = closed) to the sender. Otherwise base (DoClose); if the source is still running, OnClose 0 to the sender. Finally
    /// result (4 bytes).
    /// </summary>
    protected override void IpcClose(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length >= 8)
        {
            message.Data.AsSpan(0, 8).CopyTo(CloseData);
        }
        else
        {
            Array.Clear(CloseData);
            BitConverter.TryWriteBytes(CloseData, -1);
        }

        int r;
        if (!IsOpen)
        {
            OnClose?.Invoke(this);
            r = IsOpen ? 0 : 1;
            if (TBeoIpcClient.IsNotCall(message))
                Reply(message, "OnClose", Ints(r));
        }
        else
        {
            base.IpcClose(message);
            if (!IsOpen)
            {
                r = 1;
            }
            else
            {
                r = 0;
                if (TBeoIpcClient.IsNotCall(message))
                    Reply(message, "OnClose", Ints(0));
            }
        }
        Result(message, Ints(r));
    }

    // ---- Keys to "SourceControl" ----

    /// <summary>VMT +0x80, 0x41f0bc0: target 0 → "SourceControl".</summary>
    public override bool SendKeyDeadPress(int target, int a, int b, int c, int d, int e) =>
        base.SendKeyDeadPress(KeyTarget(target), a, b, c, d, e);

    /// <summary>VMT +0x84, 0x41f0aa0.</summary>
    public override bool SendKeyDown(int target, int a, int b, int c, int d, int e) =>
        base.SendKeyDown(KeyTarget(target), a, b, c, d, e);

    /// <summary>VMT +0x88, 0x41f0b60.</summary>
    public override bool SendKeyPress(int target, int a, int b, int c, int d, int e) =>
        base.SendKeyPress(KeyTarget(target), a, b, c, d, e);

    /// <summary>VMT +0x8C, 0x41f0b00.</summary>
    public override bool SendKeyUp(int target, int a, int b, int c, int d, int e) =>
        base.SendKeyUp(KeyTarget(target), a, b, c, d, e);

    // ---- Commands ----

    /// <summary>VMT +0x90, 0x41f0e58 "Hide": data ≥ 8 → event; without call OnHide (4 bytes) to the sender, otherwise result.</summary>
    protected virtual void IpcHide(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length < 8)
            return;
        var value = 0;
        OnHide?.Invoke(this, message.Data, ref value);
        if (TBeoIpcClient.IsNotCall(message))
            Reply(message, "OnHide", Ints(value));
        else
            Result(message, Ints(value));
    }

    /// <summary>VMT +0x94, 0x41f0f20 "Picture": 12 bytes → event; result Picture.</summary>
    protected virtual void IpcPicture(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length != 12)
            return;
        OnPicture?.Invoke(this, message.Data);
        Result(message, Ints(Picture));
    }

    /// <summary>VMT +0x98, 0x41f0ee0 "Display": 12 bytes → event; result Display.</summary>
    protected virtual void IpcDisplay(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length != 12)
            return;
        OnDisplay?.Invoke(this, message.Data);
        Result(message, Ints(Display));
    }

    /// <summary>VMT +0x9C, 0x41f0f60 "Video": 8 bytes → event; result Video.</summary>
    protected virtual void IpcVideo(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length != 8)
            return;
        OnVideo?.Invoke(this, message.Data);
        Result(message, Ints(Video));
    }

    /// <summary>VMT +0xA0, 0x41f0fa0 "Audio": 8 bytes → event; result Audio.</summary>
    protected virtual void IpcAudio(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length != 8)
            return;
        OnAudio?.Invoke(this, message.Data);
        Result(message, Ints(Audio));
    }

    /// <summary>VMT +0xA4, 0x41f0fe0 "Reactivate": 0x1D bytes → event (first dword, data). No reply.</summary>
    protected virtual void IpcReactivate(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length == 0x1D && OnReactivate is not null)
            OnReactivate(this, BitConverter.ToInt32(message.Data), message.Data);
    }

    /// <summary>
    /// VMT +0xA8, 0x41f100c: control command (16 bytes: d0 sender, d1 target, d2 extra, d3). Log, OnCommand, then the
    /// event for the command name with (d0, d2, d3). No reply. "ShiftDigit" is evaluated but is not registered.
    /// </summary>
    protected virtual void IpcControl(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length != 0x10)
            return;
        var d0 = BitConverter.ToInt32(message.Data, 0);
        var d1 = BitConverter.ToInt32(message.Data, 4);
        var d2 = BitConverter.ToInt32(message.Data, 8);
        var d3 = BitConverter.ToInt32(message.Data, 12);
        LogFmt("{0}\n  Sender: {1}; Target: {2}; Extra: {3}", Ipc.IdToName(message.Name), d0, d1, d2);
        OnCommand?.Invoke(Client, message);
        Action<TIpcSource, int, int, int>? handler = null;
        foreach (var (name, candidate) in (ReadOnlySpan<(string, Action<TIpcSource, int, int, int>?)>)[
            ("StepUp", OnStepUp), ("StepDown", OnStepDown), ("Wind", OnWind), ("Rewind", OnRewind), ("Go", OnGo),
            ("Play", OnPlay), ("Pause", OnPause), ("Stop", OnStop), ("Digit", OnDigit), ("ShiftDigit", OnShiftDigit),
            ("ControlYellow", OnControlYellow), ("ControlGreen", OnControlGreen), ("ControlBlue", OnControlBlue),
            ("ControlRed", OnControlRed), ("Menu", OnMenu), ("Exit", OnExit), ("Language", OnLanguage),
            ("Random", OnRandom), ("Record", OnRecord), ("Track", OnTrack), ("Repeat", OnRepeat)])
        {
            if (message.Name == Ipc.NameId(name))
            {
                handler = candidate;
                break;
            }
        }
        handler?.Invoke(this, d0, d2, d3);
    }

    /// <summary>VMT +0xAC, 0x41f17f0 "DebugLowSpeed": log only.</summary>
    protected virtual void IpcDebugLowSpeed(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length != 0x10)
            return;
        LogFmt("DebugLowSpeed\n  Sender: {0}; Target: {1}; Extra: {2}; Key: {3}", BitConverter.ToInt32(message.Data, 0),
            BitConverter.ToInt32(message.Data, 4), BitConverter.ToInt32(message.Data, 8), BitConverter.ToInt32(message.Data, 12));
    }

    /// <summary>VMT +0xB0, 0x41f1884 "PlayFile": data ≥ 0x100 → event.</summary>
    protected virtual void IpcPlayFile(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length >= 0x100)
            OnPlayFile?.Invoke(this, message.Data);
    }

    // ---- Report properties ----

    /// <summary>VMT +0xB4, 0x41f0528: set "Picture" (12 bytes) and OnPicture to all.</summary>
    protected virtual void UpdatePicture() => SetPropNotify("Picture", Ints(Picture), "OnPicture");

    /// <summary>VMT +0xB8, 0x41f0830: "Video" (8 bytes), OnVideo.</summary>
    protected virtual void UpdateVideo() => SetPropNotify("Video", Ints(Video), "OnVideo");

    /// <summary>VMT +0xBC, 0x41f043c: "Display" (12 bytes), OnDisplay.</summary>
    protected virtual void UpdateDisplay() => SetPropNotify("Display", Ints(Display), "OnDisplay");

    /// <summary>VMT +0xC0, 0x41f0378: "Audio" (8 bytes), OnAudio.</summary>
    protected virtual void UpdateAudio() => SetPropNotify("Audio", Ints(Audio), "OnAudio");

    /// <summary>VMT +0xC4, 0x41f0684 "UpdateStatus": "Status" (0x120 bytes), OnStatus.</summary>
    protected virtual void UpdateStatus() => SetPropNotify("Status", Status, "OnStatus");

    /// <summary>VMT +0xC8, 0x41f0614: "StatusTag", OnStatusTag.</summary>
    protected virtual void UpdateStatusTag() => SetPropNotify("StatusTag", StatusTag, "OnStatusTag");

    // Target 0 → name number of "SourceControl" (only when attached).
    private int KeyTarget(int target) => IsAttached && target == 0 ? Ipc.NameId("SourceControl") : target;
}
