using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit CommandHookProxy, class TIpcCommandHookProxy (TIpcSourceProxy, VMT 0x41f7988, size 0x228) – hooks
/// into the IR and ML hooks of TMLserverAdmin and, on certain telegrams, sends "Standby" or "AllStandby"
/// to the participant "PcCommandHook". In the rebuild the hooks run in the box thread; they only start timers whose
/// handlers send via <c>post</c> in the message loop thread.
/// </summary>
public sealed class TIpcCommandHookProxy : TIpcSourceProxy
{
    private readonly TTimer standbyTimer;     // +0x220 (50 ms)
    private readonly TTimer allStandbyTimer;  // +0x224 (50 ms)

    /// <summary>
    /// Constructor 0x41f7a84: TIpcSourceProxy.Create, Name = 'PcCommandHook' + Name, Types += ';PcCommandHookProxy',
    /// Admin +0xb8 (ML hook) = 0x41f7c78, Admin +0xb0 (IR hook) = 0x41f7dfc, two TTimer 50 ms, disabled.
    /// </summary>
    public TIpcCommandHookProxy(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc)
    {
        Client.ClientName = "PcCommandHook" + Client.ClientName;
        Client.ClientTypes = Client.ClientTypes + ";" + "PcCommandHook" + "Proxy";
        admin.MLHook = MLHook;
        admin.IRHook = HookToIR;
        standbyTimer = new TTimer { Enabled = false };
        standbyTimer.Interval = 50;
        standbyTimer.OnTimer = () => post(StandbyTimerEvent);
        allStandbyTimer = new TTimer { Enabled = false };
        allStandbyTimer.Interval = 50;
        allStandbyTimer.OnTimer = () => post(AllStandbyTimerEvent);
    }

    /// <summary>V+0x90, 0x41f7c28: attached → name number "PcCommandHook", otherwise 0.</summary>
    public override int GetTargetId() => IsAttached ? Ipc.NameId("PcCommandHook") : 0;

    /// <summary>
    /// 0x41f7c78 (ML hook Admin +0xb8, name not confirmed in the original): Handled = False; hex text to bytes (0x41c946c,
    /// at most 0x12C, effective 99); error → ODS. 80 ?? ?? 0A ?? ?? 00 11 ?? 01 → AllStandby timer on.
    /// </summary>
    private bool MLHook(object sender, string text)
    {
        if (TMLserverAdmin.HexTextToBytes(text, 0x12C) is not { } b)
        {
            Beoutils.OutputDebugString("ERROR - TIpcCommandHookProxy.HookToIR conversion error");
            return false;
        }
        if (At(b, 0) == (byte)MlNode.All && At(b, 3) == (byte)MlTelegramType.CommandA && At(b, 7) == (byte)MlPayload.StandbyHard && At(b, 6) == 0 && At(b, 9) == 1)
            allStandbyTimer.Enabled = true;
        return false;
    }

    /// <summary>
    /// 0x41f7dfc "HookToIR" (IR hook Admin +0xb0, name from the error text): Handled = False; 00 01 ?? 0C → Standby timer,
    /// 00 0F ?? 0C → AllStandby timer.
    /// </summary>
    private bool HookToIR(object sender, string text)
    {
        if (TMLserverAdmin.HexTextToBytes(text, 0x12C) is not { } b)
        {
            Beoutils.OutputDebugString("ERROR - TIpcCommandHookProxy.HookToIR conversion error");
            return false;
        }
        if (At(b, 0) == 0 && At(b, 1) == 1 && At(b, 3) == (byte)Beo4Key.Standby)
            standbyTimer.Enabled = true;
        else if (At(b, 0) == 0 && At(b, 1) == 0x0F && At(b, 3) == (byte)Beo4Key.Standby)
            allStandbyTimer.Enabled = true;
        return false;
    }

    /// <summary>0x41f7f80: off; attached → "Standby" {0, target, 0, 0} to the target (+0xC in the original stack content, Assumption 0).</summary>
    private void StandbyTimerEvent()
    {
        standbyTimer.Enabled = false;
        if (IsAttached)
            Client.Send(GetTargetId(), Ipc.NameId("Standby"), Ints(0, GetTargetId(), 0, 0));
    }

    /// <summary>0x41f7ff4: off; attached → "AllStandby" {0, target, 0, 0} to the target (+0xC Assumption 0).</summary>
    private void AllStandbyTimerEvent()
    {
        allStandbyTimer.Enabled = false;
        if (IsAttached)
            Client.Send(GetTargetId(), Ipc.NameId("AllStandby"), Ints(0, GetTargetId(), 0, 0));
    }

    // Bytes beyond the length are read by the original from the dynamic field or behind it; rebuild 0.
    private static byte At(byte[] b, int i) => i < b.Length ? b[i] : (byte)0;
}
