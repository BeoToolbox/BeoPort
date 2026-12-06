// C++ port of MlipcSystem.cs.
#pragma once

#include "IpcSystem.h"

#include "Beoutils.h"
#include "mlsrv.h"

#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>

namespace BeoIpcML {

class TMlSourceProxy;
class TPcNetMusicProxy;
class TPcNetRadioProxy;

/// <summary>
/// Original: unit MlipcSystem, class TSystem (TIpcSystem, VMT 0x42041d8, size 0x264) – the participant "System":
/// sound, option, distributing/closing the sources (BeforeOpen/BeforeClose), fan, flash commands and the receivers of the
/// MLsrv events. TIpcSystem registers the base commands (Sound, Volume…, Mute…) first; TSystem commands with the same
/// name are therefore dead (0x41ee708: first entry wins).
/// Threads (rebuild): everything here runs in the thread of the message loop; MLsrv events come in via <c>post</c>,
/// calls to MLsrv go through <see cref="AdminThread.Invoke"/>. The timers are MLsrv TTimers whose handlers run via
/// <c>post</c>.
/// C++ port: the destructor releases the timers (C#: garbage collector); the MLsrv events stay subscribed as in C#, so
/// TSystem must only be released after the box thread has ended.
/// </summary>
class TSystem final : public TIpcSystem
{
public:
    /// <summary>
    /// Ctor 0x420437c. <paramref name="applicationTerminate"/> is Application.Terminate of the original; the proxies are
    /// the fields of the main form (+0x430 … +0x43c; null if their constructor failed).
    /// </summary>
    TSystem(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post,
        std::function<void()> applicationTerminate, TMlSourceProxy* pcCdProxy, TPcNetMusicProxy* nMusicProxy,
        TPcNetRadioProxy* nRadioProxy, TMlSourceProxy* navigatorProxy);

    ~TSystem() override;

    /// <summary>Event OnShutDown (+0x1e8): command "ShutDown" (main form: Application.Terminate).</summary>
    std::function<void(TSystem&)> OnShutDown;

    /// <summary>Field +0x260 "ShutDown": IpcClose is ignored (main form sets it on WM_POWERBROADCAST).</summary>
    bool ShutDown = false;

    /// <summary>Field +0x199 "DisplayTobler" (main form with DebugAll).</summary>
    bool DisplayTobler = false;

    /// <summary>Field +0x19a: tick time before Tobler lines (setter outside the unit).</summary>
    bool ToblerTicks = false;

    /// <summary>0x4204340 (name not confirmed in the original): value to 0 … 255; check against max (not max − min); rounded up.</summary>
    static int To255(int value, int min, int max);

    /// <summary>0x42042f8 (name not confirmed in the original): 0 … 255 back into the range; Floor(x + 0.5).</summary>
    static int From255(int value, int min, int max);

    /// <summary>0x420af80 (name not confirmed in the original): mapping for AudioVideoSourceSystemStatus.</summary>
    static int AudioVideoMap(int value);

    // ---- Tobler log ----

    /// <summary>VMT +0xcc, 0x4204d7c SetToblerLog.</summary>
    void SetToblerLog(bool value);

    /// <summary>VMT +0xd0, 0x4204d90 ToblerLog. Rebuild: line to the console instead of the form's log object.</summary>
    void ToblerLog(const std::string& text);

    /// <summary>
    /// 0x4204e50 (name not confirmed in the original; debug "DisplayTobler"; main form prAdminStarted 0x42160f0): master query,
    /// DefaultVolume, option from SystemConfiguration and OptionsProgramming, PlayTimer, PRODUCT_INFO, MLServerIsRunning.
    /// </summary>
    void Connected();

    /// <summary>0x420af00 / 0x420aecc (names not confirmed in the original): "MLDistributing" = N.MUSIC or N.RADIO distributing.</summary>
    void UpdateMLDistributing();

protected:
    // ---- Life cycle ----

    /// <summary>
    /// VMT +0x3c, 0x420552c "DoCreate": report properties Distributing, VideoSource, Activator, ListenIn (OnDummy), then
    /// TIpcSystem.DoCreate (opens).
    /// </summary>
    void ClientOpened() override;

    /// <summary>VMT +0x54, 0x420699c "IpcOpen": open → result or OnOpen to the sender; otherwise open.</summary>
    void IpcOpen(TBeoIpcMessage& message) override;

    /// <summary>VMT +0x58, 0x4206a28 "System IpcClose": ignored after ShutDown; otherwise close.</summary>
    void IpcClose(TBeoIpcMessage& message) override;

    // ---- BeforeOpen / BeforeClose ----

    /// <summary>VMT +0x90, 0x4205aa4 "IpcBeforeOpen".</summary>
    void IpcBeforeOpen(TBeoIpcMessage& message) override;

    /// <summary>VMT +0x94, 0x42063b0 "IpcBeforeClose": may the source close (with/without successor)?</summary>
    void IpcBeforeClose(TBeoIpcMessage& message) override;

    // ---- Sound ----

    /// <summary>
    /// VMT +0xb8, 0x4206aa0 "UpdateSound": sound from TBOaudio (0 … 255, rounded up), Sound[7] = 0 once after
    /// UserSound, otherwise −1; Sound[8] = PLConnectVar; report only on change. Exceptions swallowed.
    /// </summary>
    void UpdateSound() override;

    /// <summary>VMT +0x98, 0x4206dc0 "AllStandby": base ("Close" to all sources), then TStandby.AllStandby (+0x70).</summary>
    void IpcAllStandby(TBeoIpcMessage& message) override;

    /// <summary>VMT +0x9c, 0x4206e04 "IpcTimer": 4 bytes → set PlayTimer (Admin +0x75), report "Timer", result.</summary>
    void IpcTimer(TBeoIpcMessage& message) override;

    /// <summary>
    /// VMT +0xa4, 0x4206e84 "IpcSound": 0x24 bytes → set sound (Loudness stays), mute speakers and headphones with
    /// "NOT value" (original: every value except −1 mutes), UpdateSound, result Sound.
    /// </summary>
    void IpcSound(TBeoIpcMessage& message) override;

    /// <summary>
    /// VMT +0xa8, 0x4206f98 "IpcSoundControl": SystemConfiguration 5 (and 7 without active PC navigator) as IR-SimulLow
    /// to the master; otherwise to TBOaudio. "TrebleDown" exists in the dispatcher, but "TrebelDown" is registered.
    /// </summary>
    void IpcSoundControl(TBeoIpcMessage& message) override;

private:
    static constexpr const char* TempMon = "Software\\Amitech\\TempMon"; // HKLM, with leading "\" in the original

    // Timer (owner Self). Name not confirmed in the original. C++ port: the handler as a template argument (C# Action).
    template <void (TSystem::*Handler)()>
    mlsrv_TTimer* CreateTimer(int interval, bool enabled);

    // ---- Helpers ----

    mlsrv_TBOaudio* A() const { return MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, admin); }

    int SysConf() const { return MLsrvApi::Call(&mlsrv_TMLsystem_get_SystemConfiguration, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, admin)); }

    // TPCnavigatorDevice (C++ port: as its base handle); null without navigator.
    mlsrv_TPCgenericDevice* Nav() const
    {
        return reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Navigator, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, admin)));
    }

    void SendTo(const std::string& clientName, const std::string& messageName, const Bytes& data)
    {
        Client().Send(Ipc().NameId(clientName), Ipc().NameId(messageName), data);
    }

    bool ClientExists(const std::string& clientName) { return Ipc().ClientExists(Ipc().NameId(clientName)); }

    int GetPropInt(const std::string& clientName, const std::string& propertyName)
    {
        return DotNet::ToInt32(GetProperty(clientName, propertyName, 4), 0);
    }

    bool IsName(int id, const std::string& name) { return id == Ipc().NameId(name); }

    static int RegCU(const std::string& key, const std::string& name, int defaultValue);

    static int RegLM(const std::string& name, int defaultValue);

    // IR-SimulLow to the video master (TMLsystem +0x40, dl 0xC0, cl 0xC1, stack code, 1, 0).
    void SimulLow(uint8_t code);

    /// <summary>0x420ac24 "IsDeviceDistributing": is the PC device behind the proxy with this target name distributing?</summary>
    int IsDeviceDistributing(int id);

    /// <summary>0x420c750 (name not confirmed in the original): close source without successor?</summary>
    bool CloseNoSuccessor(int source);

    /// <summary>0x420b134 (name not confirmed in the original): close source if <paramref name="successor"/> follows?</summary>
    bool CloseWithSuccessor(const std::string& source, const std::string& successor);

    // B(dev) in 0x420b134: device distributing, PCsources.ShutdownDistributingDevice (+0x78).
    void ShutdownIfDistributing(mlsrv_TPCgenericDevice* device);

    /// <summary>0x420cd80 "Make virtual NetMusic selection".</summary>
    void VirtualNMusic();

    /// <summary>0x420ce00 "Make virtual NetRadio selection".</summary>
    void VirtualNRadio();

    /// <summary>+0x1fc OnTimer, 0x420a7a0. Assumption: device TMLcentralSources +0xd8 (NMusic).</summary>
    void FakeNMusicTimer();

    /// <summary>+0x200 OnTimer, 0x420a9f4. Assumption: device TMLcentralSources +0xd4 (NRadio).</summary>
    void FakeNRadioTimer();

    // Common sequence of both timers. Name not confirmed in the original. Assumption: exact text "…FAKE-NMUSIC/NRADIO" not read.
    void FakeTimer(mlsrv_TTimer* timer, mlsrv_TMLgenericDevice* device, const std::string& name);

    // Report "Sound" only on change compared to +0x1b0 (0x24 bytes), then remember. Name not confirmed in the original.
    void NotifySoundIfChanged();

    /// <summary>
    /// 0x42056ec "MuteListenIn" (dispatcher for "MuteSpeaker"): in SystemConfiguration 3 without running source start
    /// ListenIn; with headphones switch the speaker supply; otherwise speakers muted/unmuted.
    /// </summary>
    void MuteListenIn();

    // ---- Own commands ----

    /// <summary>"LastVolume" (0x4207794): only on call result +0x238 (until the first UpdateSound "DefaultVolume").</summary>
    void LastVolume(TBeoIpcMessage& message);

    /// <summary>"VolumeUp" (0x42077c0): dead, because TIpcSystem registers "VolumeUp" first.</summary>
    void VolumeUp(TBeoIpcMessage& message);

    /// <summary>"VolumeDn" (0x42077f4): one step quieter, without enable and without limit.</summary>
    void VolumeDn(TBeoIpcMessage& message);

    /// <summary>"VolumeChange" (0x4207828): 4 bytes, byte 0.</summary>
    void VolumeChange(TBeoIpcMessage& message);

    /// <summary>"BassChange" (0x420784c).</summary>
    void BassChange(TBeoIpcMessage& message);

    /// <summary>"TrebleChange" (0x4207890).</summary>
    void TrebleChange(TBeoIpcMessage& message);

    /// <summary>"BalanceChange" (0x42078d8).</summary>
    void BalanceChange(TBeoIpcMessage& message);

    /// <summary>"LoudnessChange" (0x4207920): value ≠ 0 = on.</summary>
    void LoudnessChange(TBeoIpcMessage& message);

    void Change(TBeoIpcMessage& message, const std::string& text, const std::function<void(uint8_t)>& set);

    /// <summary>"PcTvDistributing" (0x4207e24): 1 byte → +0x221.</summary>
    void PcTvDistributing(TBeoIpcMessage& message);

    /// <summary>"IpcOpenBlockedFromConfig" (0x4207d88): 1 byte → +0x20c.</summary>
    void IpcOpenBlockedFromConfig(TBeoIpcMessage& message);

    /// <summary>"ShutDown" (0x4207e68): event OnShutDown, then Application.Terminate.</summary>
    void IpcShutDown(TBeoIpcMessage& message);

    /// <summary>"AMExist" (0x4209064): only on call result MasterExist C1 (+0x1dc).</summary>
    void AMExist(TBeoIpcMessage& message);

    /// <summary>
    /// "AudioVideoSourceSystemStatus" (0x4207968): from 12 bytes SOURCE_STATUS of the PC navigator (kind 2) and
    /// OnAudioVideoSourceSystemStatus to all – both only if the navigator exists.
    /// </summary>
    void AudioVideoSourceSystemStatus(TBeoIpcMessage& message);

    /// <summary>"RequestOnScreenCapabilities" (0x4207a54): PRODUCT_INFO to the video master (0x41d247c).</summary>
    void RequestOnScreenCapabilities(TBeoIpcMessage& message);

    /// <summary>"DeBlank" (0x4207a70): from 4 bytes SOURCE_STATUS of the navigator (kind 0, P5 = 0→3, 1→1, otherwise 0).</summary>
    void DeBlank(TBeoIpcMessage& message);

    /// <summary>"OnSpeakerMode" (0x4207ae4): SOURCE_STATUS of the navigator with SpeakerMode, then remember.</summary>
    void OnSpeakerMode(TBeoIpcMessage& message);

    /// <summary>"OnScreenConfigUpdated" (0x4207cf4): re-read picture format (SL) and compatibility values.</summary>
    void OnScreenConfigUpdated(TBeoIpcMessage& message);

    /// <summary>"OnScreenTerminate" (0x4207d24): stop distributing the navigator, navigator status to the video master.</summary>
    void OnScreenTerminate(TBeoIpcMessage& message);

    /// <summary>"SystemAudioSettingsChanged" (0x420df64).</summary>
    void SystemAudioSettingsChanged(TBeoIpcMessage& message);

    /// <summary>"DrPanic" (0x4207b60): box debug: 0 = RESET (F1 35), 1/2 = memory dump A/B (F1 32 13 D0/D6, timer).</summary>
    void DrPanic(TBeoIpcMessage& message);

    // WR/debug to the box (post office +0x18). Name not confirmed in the original.
    void BoxDebug(std::initializer_list<uint8_t> data);

    /// <summary>
    /// "OnGUI" (0x420a3d0, debug "IPCONGUI"): once with 0x48 bytes and d[0] = 1: Sound[0] = DefaultVolume, OnSoundReset,
    /// report option; start PcPc if "DefaultPC" = 1 and not "Resuming" (BeoLinkMedia prevents that).
    /// </summary>
    void OnGUI(TBeoIpcMessage& message);

    // ---- Flash ----

    /// <summary>
    /// "PrepareForFlash" (0x4207ef4): read the box firmware, check the flash file (BLA_USB2.HEX or BLMEDIA.HEX), result
    /// as OnPrepareForFlash to AdvancedConfigIpc (1 old, 2 current, 3 file invalid, 4 missing, 5 newer available).
    /// </summary>
    void PrepareForFlash(TBeoIpcMessage& message);

    // Path of the flash file: directory from the data (0x100 bytes, file exists) or next to the EXE. Name not confirmed in the original.
    static std::string FlashPath(TBeoIpcMessage& message, const std::string& file, const std::function<void(const std::string&, bool)>& log);

    /// <summary>
    /// "RunFlash" (0x42083f8): debug switches, error simulation, flash file, close all ML sources, video off, then
    /// start flashing (FL VMT +0x20). The flash object (TBLactiveFlash, unit HWpstOfc) is not rebuilt in MLsrv;
    /// flashing itself is therefore not possible (message in the log).
    /// </summary>
    void RunFlash(TBeoIpcMessage& message);

    /// <summary>"ActivateNewFlash" (0x4208e6c): F VMT +0x30 (USB proxy); not present in the rebuild.</summary>
    void ActivateNewFlash(TBeoIpcMessage& message);

    // ---- Event handlers ----

    /// <summary>0x4207598 (Admin +0xd0) "DeviceAdminStatusChange:".</summary>
    void DeviceAdminStatusChange();

    /// <summary>0x42090b4 (Admin +0xd8) "DeviceAdminRealStandbyDone".</summary>
    void DeviceAdminRealStandbyDone();

    /// <summary>0x42075e0 (TBOaudio +0x40) "DeviceAudioMuteChange".</summary>
    void DeviceAudioMuteChange(bool mute);

    /// <summary>0x420a728 (TBOaudio +0x50) "DeviceAudioVolumeChange".</summary>
    void DeviceAudioVolumeChange();

    /// <summary>0x420a764 (TBOaudio +0x38) "DeviceAudioStatusChange".</summary>
    void DeviceAudioStatusChange();

    /// <summary>0x420dfa4 (post office +0x78): PowerLink reported → Sound[8].</summary>
    void PLConnectChange(bool value);

    /// <summary>0x4207644 (post office +0x98) "PostOfficeStatusWarning: ".</summary>
    void PostOfficeStatusWarning(int code, const std::string& text);

    /// <summary>0x4208e94 (UserMasterExistQuery +0x40) "MasterExistResponse".</summary>
    void MasterExistResponse(uint8_t address, bool exists);

    /// <summary>0x420afd0 (TMasterExist +0x30): screen on the PC → compatibility, OnRequestOnScreenCapabilities to all.</summary>
    void OnScreenCapabilitiesResult(uint8_t value);

    /// <summary>
    /// 0x4209178 (TMLcentralSources +0x58) "DeviceSourcesStatusChange": property "Activator"; if an ML source runs,
    /// close PcPc after 1 s; with MixSound SoundSw 3 for audio sources.
    /// </summary>
    void DeviceSourcesStatusChange();

    /// <summary>0x42093c4 (timer +0x1f4) "PcOffTimer": "Close" to PcPc.</summary>
    void PcOffTimer();

    /// <summary>0x4206310 (timer +0x1f8): open PcPc as soon as the box is initialized.</summary>
    void PcPcStartTimer();

    /// <summary>0x4209448 (TMLcentralSources +0x80) "DeviceReactivation": "Play" and "Reactivate" to the ML source.</summary>
    void DeviceReactivation(mlsrv_TMLgenericDevice* device);

    /// <summary>0x420b05c (TMLcentralSources +0xa0): net source replaced by the master → N.MUSIC/N.RADIO follows.</summary>
    void NMusicFollow(uint8_t source);

    /// <summary>
    /// 0x4209b58 "PCDeviceReactivation.," (TPCsources +0x68 with f = 1, +0x70 ReactivateFromML with f = 0): "Reactivate"
    /// (0x1D bytes) to the PC source of the device.
    /// </summary>
    void PCDeviceReactivation(mlsrv_TPCgenericDevice* device, int f);

    /// <summary>0x420db74 (post office +0x90) FanStatus: CPU temperature and fan into the registry (TempMon).</summary>
    void FanStatus(const Bytes& b);

    /// <summary>0x420deb4 (post office +0x40): "MLSystemRestart" (10000) to SourceControl.</summary>
    void MLSystemRestart();

    /// <summary>0x420de14 (timer +0x208): repeat memory dump up to three times.</summary>
    void DrPanicTimer();

    /// <summary>
    /// 0x420ce80 "FAN-timer service routine" (timer +0x204, 30 s): compute the fan value from the temperatures (registry TempMon),
    /// report "TemperatureStatus" and FanControl (F9) to the box. Only with initialized box, firmware ≥ 0x185
    /// and without BM5FANTestMode.
    /// </summary>
    void FanTimer();

    mlsrv_TMLserverAdmin* admin;
    std::function<void(std::function<void()>)> post;
    std::function<void()> applicationTerminate;

    // Proxies of the main form (+0x430 PcCD, +0x434 Nradio, +0x438 Nmusic, +0x43c Navigator).
    TMlSourceProxy* pcCdProxy;
    TPcNetRadioProxy* nRadioProxy;
    TPcNetMusicProxy* nMusicProxy;
    TMlSourceProxy* navigatorProxy;

    // ---- Fields (from +0x17c) ----
    std::array<int, 5> temperature{};     // +0x180 "TemperatureStatus"
    int mixSound = 0;                     // +0x194
    bool toblerLog = false;               // +0x198
    int flashRetries = 0;                 // +0x19c (otherwise only FlashError, see RunFlash)
    int flashRetryCountMax = 0;           // +0x1a0
    int flashStartAddress = 0;            // +0x1a4
    std::string flashFile;                // +0x1a8
    int plConnect = 0;                    // +0x1ac "PLConnectVar"
    std::array<int, 9> soundSent{};       // +0x1b0
    int masterExistC1 = 0;                // +0x1dc
    int masterExistC0 = 0;                // +0x1e0
    bool created = false;                 // +0x1f0 (never read)
    mlsrv_TTimer* pcOffTimer = nullptr;      // +0x1f4
    mlsrv_TTimer* pcPcStartTimer = nullptr;  // +0x1f8
    mlsrv_TTimer* fakeNMusicTimer = nullptr; // +0x1fc
    mlsrv_TTimer* fakeNRadioTimer = nullptr; // +0x200
    mlsrv_TTimer* fanTimer = nullptr;        // +0x204
    mlsrv_TTimer* drPanicTimer = nullptr;    // +0x208
    bool openBlockedFromConfig = false;   // +0x20c
    int usaMode = 0;                      // +0x210 (only read in the ctor)
    int activator = 0;                    // +0x214 property "Activator"
    int listenIn = 0;                     // +0x218 property "ListenIn" (start value)
    int onGuiDone = 0;                    // +0x21c
    bool pcTvDistributing = false;        // +0x221
    int postOfficeTimeout = 0;            // +0x224 (never read)
    int localVolumeKey = 0;               // +0x234 (never read)
    int lastVolume = 0;                   // +0x238
    int defaultVolume = 0;                // +0x23c
    int fDistributing = 0;                // +0x248 "FDistributing", property "Distributing"
    int specificDistrib = 0;              // +0x250 "SpecificDistrib"
    int videoSource = 0;                  // +0x254 property "VideoSource"
    int fan = 0;                          // +0x258
    int drPanicCount = 0;                 // +0x25c
    // +0x22c (WideString) and +0x230 are only set to empty/0 in the ctor by the original; not rebuilt.
};

} // namespace BeoIpcML
