// C++ port of ProxiesTests.cs.
#include "TestRunner.h"

#include "BeoMediaCommunication.h"
#include "BeoTaggedArray.h"
#include "IpcSourceProxy.h"
#include "MlSourceProxy.h"
#include "PcNavigatorProxy.h"
#include "PcNetMusicProxy.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

using namespace BeoIpcML;
using namespace testrunner;

namespace {

void SenderFromActivator(int activator, int audioVideoIdent, int expected)
{
    CHECK_EQ(expected, TMlSourceProxy::SenderOf(activator, [audioVideoIdent] { return audioVideoIdent; }));
}

void Bedienbefehl_Zuordnung(uint8_t cmd, std::optional<std::string> expected)
{
    CHECK_EQ(expected, TMlSourceProxy::IrCommandName(cmd));
}

void Navigator_Videokennung(uint8_t value, int expected)
{
    CHECK_EQ(expected, TPcNavigatorProxy::VideoIdentOf(value));
}

void InfoTag_Art(uint8_t value, uint8_t expected)
{
    CHECK_EQ(expected, TPcNetMusicProxy::InfoMode(value));
}

Bytes TaggedArray(const Bytes& key, const Bytes& payload)
{
    const auto length = 4 + 0x14 + static_cast<int>(payload.size());
    Bytes data(static_cast<size_t>(length));
    DotNet::TryWriteBytes(data, 0, length ^ 0x42544147);
    std::copy(key.begin(), key.end(), data.begin() + 4);
    DotNet::TryWriteBytes(data, 0x14, static_cast<int>(payload.size()));
    std::copy(payload.begin(), payload.end(), data.begin() + 0x18);
    return data;
}

} // namespace

TEST(ProxiesTests, SetTarget_aus_Proxy_Kennung)
{
    const auto [name, types] = TIpcSourceProxy::TargetNamesOf("Proxy:0001", "SourceProxy", "PcCd");
    CHECK_EQ(std::string("PcCdProxy:0001"), name);
    CHECK_EQ(std::string("SourceProxy;PcCdProxy"), types);
    CHECK_EQ(std::string("PcCd"), TIpcSourceProxy::TargetNameOf(name));
}

TEST(ProxiesTests, SetTarget_ersetzt_altes_Ziel)
{
    const auto [name, types] = TIpcSourceProxy::TargetNamesOf("PcCdProxy:0001", "SourceProxy;PcCdProxy", "PcWeb");
    CHECK_EQ(std::string("PcWebProxy:0001"), name);
    CHECK_EQ(std::string("SourceProxy;PcWebProxy"), types);
}

TEST(ProxiesTests, SetTypes_haengt_Ziel_hinten_an)
{
    CHECK_EQ(std::string("SourceProxy;PcSourceProxy;PcNetMusicProxy"), TIpcSourceProxy::TypesOf("PcNetMusic", "SourceProxy;PcSourceProxy"));
}

TEST(ProxiesTests, SetTypes_ohne_Ziel_und_ohne_Wert)
{
    CHECK_EQ(std::string("SourceProxy"), TIpcSourceProxy::TypesOf("", "SourceProxy"));
    CHECK_EQ(std::string("PcCdProxy"), TIpcSourceProxy::TypesOf("PcCd", ""));
}

TEST(ProxiesTests, TaggedArray_Find_und_Release)
{
    TBeoTaggedArray tags;
    tags.Update(TaggedArray(TPcNetMusicProxy::InfoTagKey, {1, 0, 0, 0, 9}));
    auto p = tags.Find(TPcNetMusicProxy::InfoTagKey, 5);
    CHECK_EQ(std::optional<int>(0x18), p);
    THROWS(EBeoException, tags.Clear()); // locked
    tags.Release(p);
    CHECK_EQ(std::optional<int>(), p);
    tags.Clear();
    CHECK(!tags.Data().has_value());
}

TEST(ProxiesTests, TaggedArray_zu_kleiner_Eintrag_wird_freigegeben)
{
    TBeoTaggedArray tags;
    tags.Update(TaggedArray(TPcNetMusicProxy::InfoTagKey, {1, 2, 3}));
    CHECK_EQ(std::optional<int>(), tags.Find(TPcNetMusicProxy::InfoTagKey, 0x82D));
    tags.Clear(); // no longer locked
}

TEST(ProxiesTests, TaggedArray_ungueltiger_Inhalt)
{
    THROWS(EBeoException, TBeoTaggedArray().Update(Bytes(8)));
}

TEST(ProxiesTests, SenderFromActivator_1) { SenderFromActivator(1, 0, 2); }
TEST(ProxiesTests, SenderFromActivator_2) { SenderFromActivator(2, 0, 7); }
TEST(ProxiesTests, SenderFromActivator_3) { SenderFromActivator(3, 0, 0); }
TEST(ProxiesTests, SenderFromActivator_4) { SenderFromActivator(0, 2, 5); }
TEST(ProxiesTests, SenderFromActivator_5) { SenderFromActivator(0, 1, 3); }
TEST(ProxiesTests, SenderFromActivator_6) { SenderFromActivator(4, -1, 3); }

TEST(ProxiesTests, Bedienbefehl_Zuordnung_1) { Bedienbefehl_Zuordnung(0x00, "Digit"); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_2) { Bedienbefehl_Zuordnung(0x09, "Digit"); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_3) { Bedienbefehl_Zuordnung(0x0A, std::nullopt); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_4) { Bedienbefehl_Zuordnung(0x1E, "StepUp"); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_5) { Bedienbefehl_Zuordnung(0x20, "Track"); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_6) { Bedienbefehl_Zuordnung(0x35, "Play"); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_7) { Bedienbefehl_Zuordnung(0xC1, "Random"); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_8) { Bedienbefehl_Zuordnung(0xC3, "Repeat"); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_9) { Bedienbefehl_Zuordnung(0xD9, "ControlRed"); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_10) { Bedienbefehl_Zuordnung(0x70, "Continue"); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_11) { Bedienbefehl_Zuordnung(0x74, std::nullopt); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_12) { Bedienbefehl_Zuordnung(0x79, "Continue"); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_13) { Bedienbefehl_Zuordnung(0x7E, "Release"); }
TEST(ProxiesTests, Bedienbefehl_Zuordnung_14) { Bedienbefehl_Zuordnung(0x7F, "Exit"); }

TEST(ProxiesTests, Navigator_Videokennung_1) { Navigator_Videokennung(0, -1); }
TEST(ProxiesTests, Navigator_Videokennung_2) { Navigator_Videokennung(1, -1); }
TEST(ProxiesTests, Navigator_Videokennung_3) { Navigator_Videokennung(2, 4); }
TEST(ProxiesTests, Navigator_Videokennung_4) { Navigator_Videokennung(3, 8); }
TEST(ProxiesTests, Navigator_Videokennung_5) { Navigator_Videokennung(4, 5); }
TEST(ProxiesTests, Navigator_Videokennung_6) { Navigator_Videokennung(5, 6); }
TEST(ProxiesTests, Navigator_Videokennung_7) { Navigator_Videokennung(6, 7); }
TEST(ProxiesTests, Navigator_Videokennung_8) { Navigator_Videokennung(7, 4); }
TEST(ProxiesTests, Navigator_Videokennung_9) { Navigator_Videokennung(0xFF, -1); }

TEST(ProxiesTests, InfoTag_Art_1) { InfoTag_Art(0, 2); }
TEST(ProxiesTests, InfoTag_Art_2) { InfoTag_Art(1, 1); }
TEST(ProxiesTests, InfoTag_Art_3) { InfoTag_Art(2, 0); }
TEST(ProxiesTests, InfoTag_Art_4) { InfoTag_Art(3, 3); }
TEST(ProxiesTests, InfoTag_Art_5) { InfoTag_Art(4, 4); }
TEST(ProxiesTests, InfoTag_Art_6) { InfoTag_Art(5, 2); }

TEST(ProxiesTests, InfoTag_Kopf_und_Texte)
{
    Bytes d(0x82D);
    const auto writeUInt16 = [&d](size_t at, uint16_t value) {
        d[at] = static_cast<uint8_t>(value);
        d[at + 1] = static_cast<uint8_t>(value >> 8);
    };
    writeUInt16(0x614, 0x1234);
    writeUInt16(0x618, 0x5678);
    writeUInt16(0x61C, 0x9ABC);
    writeUInt16(0x620, 0xDEF0);
    d[0x824] = 0x11;
    d[0x828] = 2;
    d[0x304] = 3;
    d[0x305] = 'A';
    d[0x306] = 'B';
    d[0x307] = 'C';
    d[0x724] = 1;
    d[0x725] = static_cast<uint8_t>('Z');
    CHECK_EQ((Bytes{0, 0x12, 0x34, 0, 0x7A, 0x11, 0x56, 0x78, 0xDE, 0xF0, 0x9A, 0xBC}), TPcNetMusicProxy::InfoHeader(d, 0, 0x7A));
    CHECK_EQ((std::vector<std::string>{"ABC", "", "", "", "", "Z"}), TPcNetMusicProxy::InfoTexts(d, 0));
}
