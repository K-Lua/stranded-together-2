// The real transports: many nodes over loopback UDP sockets on real time, and the join codes.
#include <chrono>
#include <cstring>
#include <memory>
#include <random>
#include <thread>

#include "check.hpp"
#include "core/node.hpp"
#include "net/join_code.hpp"
#include "net/udp_transport.hpp"

using namespace st2;

static void Random(u8* p, std::size_t n) { static std::random_device rd; while (n--) *p++ = static_cast<u8>(rd()); }
static u64 Now() { return static_cast<u64>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }

static void TestUdp() {
    constexpr unsigned kN = 8;
    struct Game { std::unique_ptr<UdpTransport> t; std::unique_ptr<Node> node; };
    std::vector<Game> g(kN);
    constexpr u8 kThing = 20;
    for (unsigned i = 0; i < kN; ++i) {
        g[i].t = std::make_unique<UdpTransport>(static_cast<u16>(0), true);
        CHECK(g[i].t->ok());
        NodeConfig c;
        c.host = i == 0;
        c.secret = "ABCDEFGHJKMNPQRSTVWX";
        c.name = "P" + std::to_string(i);
        c.build = "t";
        c.token = 100 + i;
        if (i) c.host_addr = UdpTransport::Make(0x7F000001, g[0].t->port());
        g[i].node = std::make_unique<Node>(*g[i].t, c, Random, [](const std::string&) {});
        TypeInfo t;
        t.fields = 2;
        t.players_create = true;
        g[i].node->replica().Register(kThing, t);
    }
    const u64 start = Now();
    const auto until = [&](u64 ms, auto done) {
        for (const u64 end = Now() + ms; Now() < end;) {
            for (Game& x : g) x.node->Tick(Now());
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    CHECK(until(5000, [&] { for (Game& x : g) if (x.node->state() != Node::State::up || x.node->Players().size() != kN) return false; return true; }));
    // Everybody makes something; everybody has all of it.
    for (Game& x : g) {
        const ObjKey k = MakeKey(kThing, MadeId(x.node->self(), 1));
        CHECK(x.node->replica().Create(k));
        const u32 v = 1000u + x.node->self();
        x.node->replica().Set(k, 0, &v, 4);
    }
    CHECK(until(5000, [&] {
        for (Game& x : g) for (unsigned p = 0; p < kN; ++p) {
            const Object* o = x.node->replica().Find(MakeKey(kThing, MadeId(static_cast<PlayerId>(p), 1)));
            u32 v = 0;
            if (!o || o->at(0).size() != 4) return false;
            std::memcpy(&v, o->at(0).data(), 4);
            if (v != 1000 + p) return false;
        }
        return true;
    }));
    // A save-sized message to all of them, over real sockets.
    Bytes save(4u << 20);
    for (std::size_t i = 0; i < save.size(); ++i) save[i] = static_cast<u8>(i * 31 >> 3);
    CHECK(g[0].node->Send(kEverybody, 100, save, Chan::bulk));
    std::vector<bool> got(kN);
    CHECK(until(40000, [&] {
        bool all = true;
        for (unsigned i = 1; i < kN; ++i) {
            for (Event& e : g[i].node->TakeEvents()) if (e.id == 100) got[i] = e.data == save;
            all = all && got[i];
        }
        return all;
    }));
    std::printf("8 players over UDP: done in %llu ms\n", static_cast<unsigned long long>(Now() - start));
    // One leaves; the others notice.
    g[3].node->Close(Now());
    CHECK(until(5000, [&] { for (unsigned i = 0; i < kN; ++i) if (i != 3 && g[i].node->Players().size() != kN - 1) return false; return true; }));
    CHECK_EQ(UdpTransport::Parse("192.168.1.5:27020"), UdpTransport::Make(0xC0A80105, 27020));
    CHECK_EQ(UdpTransport::Parse("nonsense"), 0u);
}

static void TestJoinCode() {
    JoinCode a{NewSecret(Random), "76561198000000000", "0.1.0"}, b;
    const std::string s = FormatCode(a);
    CHECK(ParseCode(s, b) == CodeStatus::ok);
    CHECK(b.secret == a.secret && b.address == a.address && b.version == a.version);
    CHECK_EQ(b.steam_id(), 76561198000000000ull);
    std::string low = "hey, join me:\n  ";
    for (char c : s) low += static_cast<char>(std::tolower(c));
    CHECK(ParseCode(low + "\r\n", b) == CodeStatus::ok && b.secret == a.secret);
    // One wrong letter: the two check characters miss about one in a thousand, so many codes are counted instead of one random one tried.
    int missed = 0;
    for (int i = 0; i < 5000; ++i) {
        std::string wrong = FormatCode({NewSecret(Random), "76561198000000000", "0.1.0"});
        wrong[6] = wrong[6] == 'A' ? 'B' : 'A';
        const CodeStatus c = ParseCode(wrong, b);
        CHECK(c == CodeStatus::bad_check || c == CodeStatus::ok);
        if (c == CodeStatus::ok) ++missed;
    }
    std::printf("one wrong letter not noticed: %d of 5000\n", missed);
    CHECK(missed < 25);
    CHECK(ParseCode("", b) == CodeStatus::empty);
    CHECK(ParseCode("DST1-AAAAA-AAAAA-AAAAA-AAAAA-AA@76561198000000000", b) == CodeStatus::other_game);
    CHECK(ParseCode(s.substr(0, 20), b) == CodeStatus::bad_length);
    CHECK(ParseCode(s.substr(0, s.size() - 12), b) != CodeStatus::ok);
    JoinCode lan{a.secret, "192.168.0.7:27020", ""};
    CHECK(ParseCode(FormatCode(lan), b) == CodeStatus::ok && b.address == lan.address && b.steam_id() == 0);
    CHECK(ParseConnectString(ConnectString(a), b) && b.secret == a.secret);
    CHECK(ParseConnectString("\"DS2.exe\" -x " + ConnectString(a), b));
    CHECK(!ParseConnectString("+st2_joinDST2", b));
    // Random junk never crashes. Two check characters let about one damaged code in a thousand pass; the host's own check then refuses it.
    int passed = 0;
    std::mt19937 r(1);
    for (int i = 0; i < 20000; ++i) {
        std::string j = s;
        for (int k = 0; k < 3; ++k) j[r() % j.size()] = static_cast<char>(r() % 95 + 32);
        if (ParseCode(j, b) == CodeStatus::ok && !(b.secret == a.secret && b.address == a.address)) ++passed;
    }
    CHECK(passed < 100);
}

int main(int argc, char** argv) {
    const std::string t = argc > 1 ? argv[1] : "";
    if (t.empty() || t == "udp") TestUdp();
    if (t.empty() || t == "joincode") TestJoinCode();
    std::puts("ok");
    return 0;
}
