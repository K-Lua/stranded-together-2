// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The other players as people: everyone sends their own Sam's place and pose, everyone draws one body per other player.
// Bodies are kept per player number; nothing here knows how many there are.
#include <algorithm>
#include <cmath>
#include <deque>
#include <mutex>

#include "../feature.hpp"
#include "../transfer.hpp"
#include "../world.hpp"
#include "players.hpp"
#include "players_beside.hpp"
#include "players_bodies.hpp"
#include "ride.hpp"
#include "world_holograms.hpp"
#include "world_common.hpp"

namespace st2 {
namespace {
using bodies::Body;
using bodies::Transform;

bind::Fn<void(u8* player, const void* transform, int mode, void*, u8)> TeleportSam{"players", "PlayerTeleport"};
bind::Fn<u8(const double* from, const double* to, u32 layer, u8* without, u8 and_its_children, u8, u64, double* hit, float* normal, u32* material, u8** entity, u8** body, i32* part, u32*)>
    IntersectLine{"players", "Script_IntersectLine"};
constexpr u32 kPlayer = 8;              // the collision layer of the player: what he stands on and walks into, floors of houses as well

constexpr double kSilent = 10000;       // ms: a game that ended or lost its line has its place kept for minutes, but must not stand there frozen
constexpr double kDrawDistance = 400;   // metres; further away nobody can be made out
constexpr double kJump = 10;            // a longer way than this in one step is a teleport

struct Frame {
    double ms = 0;
    u16 area = 0;
    u8 flags = 0;                       // 1 = to be seen, 2 = on foot, 4 = hangs on something, and seat says where on it
    double pos[3]{};
    pose::Quat rot;
    pose::Pose pose;
    float seat[3]{};
    pose::Quat seat_rot;
    std::int8_t joint = -1;                  // seen from this joint of it, -1: from the thing itself
};
Bytes Encode(const Frame& f) {
    Bytes b;
    Writer w(b);
    w.F64(f.ms);
    w.U16(f.area);
    w.U8(f.flags);
    for (double p : f.pos) w.U32(static_cast<u32>(static_cast<i32>(std::llround(std::clamp(p, -2e6, 2e6) * 1000))));
    u8 q[6];
    pose::Pack(f.rot, q);
    w.Raw(q, 6);
    pose::Write(w, f.pose);
    if (f.flags & 4) {
        for (float p : f.seat) w.U16(static_cast<u16>(static_cast<i16>(p * 1000)));
        pose::Pack(f.seat_rot, q);
        w.Raw(q, 6);
        w.U8(static_cast<u8>(f.joint));
    }
    return b;
}
bool Decode(const Bytes& b, Frame& f) {
    Reader r(b);
    f.ms = r.F64();
    f.area = r.U16();
    f.flags = r.U8();
    for (double& p : f.pos) p = static_cast<i32>(r.U32()) / 1000.0;
    const u8* q = r.Take(6);
    if (!q) return false;
    f.rot = pose::Unpack(q);
    if (!pose::Read(r, f.pose)) return false;
    if (f.flags & 4) {
        for (float& p : f.seat) p = static_cast<float>(r.Pod<i16>()) / 1000;
        q = r.Take(6);
        if (!q) return false;
        f.seat_rot = pose::Unpack(q);
        f.joint = static_cast<std::int8_t>(r.U8());
    }
    return r.done() && std::isfinite(f.ms);
}
double Distance(const double a[3], const double b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
Transform ToTransform(const Frame& f) {
    Transform t;
    std::copy(f.pos, f.pos + 3, t.pos);
    pose::ToMatrix(f.rot, t.rot);
    return t;
}

// The three rows of a matrix are the axes.
float Dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void ToSeat(Frame& f, const Transform& own, const Transform& on) {
    float d[3], m[9];
    for (int i = 0; i < 3; ++i) d[i] = static_cast<float>(own.pos[i] - on.pos[i]);
    if (!(Dot(d, d) < 16)) return;
    for (int i = 0; i < 3; ++i) {
        f.seat[i] = Dot(d, on.rot + 3 * i);
        for (int k = 0; k < 3; ++k) m[3 * i + k] = Dot(own.rot + 3 * i, on.rot + 3 * k);
    }
    f.seat_rot = pose::FromMatrix(m);
    f.flags |= 4;
}

std::vector<players::Drawn> g_drawn;

struct Remote {
    std::deque<Frame> frames;           // by time
    std::string model = "sam";
    std::unique_ptr<Body> body;
    double delay = 100;                 // ms behind the sender, as much as the line needs
    double last_pos[3]{};
    const u8* ride = nullptr;           // the vehicle he was drawn on, and where that was
    double ride_pos[3]{};
    float seat[3]{};                    // where on it he belongs in this frame
    pose::Quat seat_rot;
    i32 joint = -1;
    struct Held { int n = 0; double sum = 0, most = 0, speed = 0; } held, drawn;   // how far from there he was before he was put right, and in the picture
    u32 made = 0;

    void Add(Frame f, double now) {
        if (!frames.empty() && f.ms <= frames.back().ms) {
            if (frames.back().ms - f.ms < 5000) return;
            frames.clear();             // the sender's clock was set anew
        }
        const double late = now - f.ms;  // the age on arrival decides how far behind to draw
        const double want = std::clamp(late + 50, 60.0, 400.0);
        delay += (want - delay) * (want > delay ? 0.2 : 0.01);
        frames.push_back(std::move(f));
        while (frames.size() > 40) frames.pop_front();
    }
    bool At(double ms, Frame& out) {
        if (frames.empty()) return false;
        while (frames.size() > 2 && frames[1].ms <= ms) frames.pop_front();
        const Frame& a = frames.front();
        if (frames.size() == 1 || ms <= a.ms) { out = a; return true; }
        const Frame& b = frames[1];
        const float t = static_cast<float>(std::clamp((ms - a.ms) / std::max(1.0, b.ms - a.ms), 0.0, 1.0));
        if (Distance(a.pos, b.pos) > kJump || a.area != b.area) { out = t < 1 ? a : b; return true; }
        out = b;
        for (int i = 0; i < 3; ++i) out.pos[i] = a.pos[i] + (b.pos[i] - a.pos[i]) * t;
        out.rot = pose::Blend(a.rot, b.rot, t);
        if (a.flags & b.flags & 4 && a.joint == b.joint) {
            for (int i = 0; i < 3; ++i) out.seat[i] = a.seat[i] + (b.seat[i] - a.seat[i]) * t;
            out.seat_rot = pose::Blend(a.seat_rot, b.seat_rot, t);
        }
        out.pose.hips = pose::Blend(a.pose.hips, b.pose.hips, t);
        for (std::size_t j = 0; j < pose::kJoints; ++j) out.pose.rot[j] = pose::Blend(a.pose.rot[j], b.pose.rot[j], t);
        for (std::size_t i = 0; i < pose::kHands.size(); ++i) {
            if (a.pose.hands >> i & b.pose.hands >> i & 1) out.pose.hand[i] = pose::Blend(a.pose.hand[i], b.pose.hand[i], t);
            else out.pose.rot[static_cast<std::size_t>(pose::kHands[i])] = b.pose.rot[static_cast<std::size_t>(pose::kHands[i])];   // taken up or let go: no way in between
        }
        return true;
    }
};

class Players : public Feature {
public:
    Players() : Feature("players", 10) {}
    void Setup() override { bodies::Setup(); }
    void Types() override {
        TypeInfo b;
        b.players_create = b.dies_with_owner = true;
        b.interval_ms = 33;
        b.priority = 4;
        b.relevance = [this](PlayerId to, ObjKey key) { return Relevance(to, key); };
        session::Define(kBody, "body", b);
        TypeInfo l;
        l.players_create = l.dies_with_owner = true;
        l.interval_ms = 250;
        l.fields = kLookFields;
        session::Define(kLook, "look", l);
    }
    void SessionStart() override {
        others_.clear();
        const u64 id = MadeId(session::Self(), 0);
        session::Create(MakeKey(kBody, id));
        session::Create(MakeKey(kLook, id));
        session::Set(MakeKey(kLook, id), 0, g_set.model.data(), g_set.model.size());
        next_ = 0;
        // After a reconnect only what differs is reported: the looks of those who stayed have to be read again.
        for (const auto& u : session::All(kLook)) Look(u);
    }

    // The others go by this list and touch what it names: it must not outlive the bodies.
    void Stopped() override {
        g_drawn.clear();
        echo_.reset();
        others_.clear();
    }

    void Before(float) override {
        if (measures_) for (auto& [id, r] : others_) if (VehicleOf(id) == r.ride) Measure(r, r.drawn);   // as the last frame left them
        bodies::Observe(g_world.in ? g_world.entity : nullptr);
        for (const auto& u : session::Updates(kLook)) Look(u);
        for (const auto& u : session::Updates(kBody)) {
            const PlayerId who = Whose(u);
            if (who == kNobody) continue;
            if (u.removed) {
                // Only the body: the look may already be that of the next one in this place.
                if (const auto it = others_.find(who); it != others_.end()) { it->second.frames.clear(); it->second.body.reset(); }
                std::lock_guard l(places_mutex_);
                places_.erase(who);
                continue;
            }
            Frame f;
            if (u.data.empty() || u.data[0].empty()) continue;
            if (!Decode(u.data[0], f)) { ++counters["bad_frames"]; continue; }
            Keep(who, f);
            others_[who].Add(std::move(f), session::Ms());
            ++counters["frames_in"];
        }
        StepAside();
        g_drawn.clear();
        i64 drawn = 0;
        for (auto& [id, r] : others_) drawn += Draw(id, r);
        if (!session::Up() && !others_.empty()) others_.clear();
        Echo();
        counters["others"] = static_cast<i64>(others_.size());
        counters["drawn"] = drawn;
    }
    void After(float) override {
        for (auto& [id, r] : others_) {
            if (measures_) Measure(r, r.held);
            Sit(r, id);
        }
        if (!session::Up()) return;
        const u64 now = NowMs();
        if (now < next_) return;
        next_ = now + 33;
        Frame f;
        if (!Mine(f)) return;
        Keep(session::Self(), f);
        session::Set(MakeKey(kBody, MadeId(session::Self(), 0)), 0, Encode(f));
        ++counters["frames_out"];
    }

    // players echo <model> [metres to his right] [metres ahead]      players echo off      players list      players seats: how the others sat in their vehicles since the last question
    std::string Command(const std::vector<std::string>& a) override {
        if (a.size() >= 2 && a[0] == "echo") {
            echo_.reset();
            if (a[1] == "off") return Ok();
            if (!bodies::FindKind(a[1])) return Fail("no such model");
            echo_ = std::make_unique<Remote>();
            echo_->model = a[1];
            echo_at_[0] = a.size() > 2 ? static_cast<float>(std::atof(a[2].c_str())) : 1.5f;
            echo_at_[1] = a.size() > 3 ? static_cast<float>(std::atof(a[3].c_str())) : 0;
            return Ok();
        }
        if (a.size() == 1 && a[0] == "seats") {
            measures_ = true;
            std::string s;
            for (auto& [id, r] : others_) {
                const Remote::Held b = std::exchange(r.held, {}), h = std::exchange(r.drawn, {});
                if (!h.n) continue;
                s += (s.empty() ? "" : ",") + Json().Int("who", id).Int("frames", h.n).Num("mean_mm", h.sum / h.n * 1000, 1).Num("most_mm", h.most * 1000, 1).Num("speed", h.speed, 1)
                    .Num("before_mean_mm", b.n ? b.sum / b.n * 1000 : 0, 1).Num("before_most_mm", b.most * 1000, 1)
                    .Num("x", r.seat[0], 3).Num("y", r.seat[1], 3).Num("z", r.seat[2], 3).Int("joint", r.joint).Object();
            }
            return Ok("\"seats\":[" + s + "]");
        }
        if (a.size() == 1 && a[0] == "list") {
            std::string s;
            const auto add = [&](const std::string& who, const Remote& r) {
                s += Fmt("%s{\"who\":\"%s\",\"model\":\"%s\",\"delay\":%.0f,\"frames\":%zu,\"body\":\"%s\"}", s.empty() ? "" : ",", who.c_str(),
                         r.model.c_str(), r.delay, r.frames.size(), r.body ? r.body->Describe().c_str() : "none");
            };
            for (const auto& [id, r] : others_) add(std::to_string(id), r);
            if (echo_) add("echo", *echo_);
            return Ok("\"players\":[" + s + "]");
        }
        return Fail("echo <model> [right] [ahead], echo off, list, seats");
    }

private:
    // The other player an object is about. By its key: a removed object has no owner any more.
    static PlayerId Whose(const session::Update& u) {
        const PlayerId who = MadeBy(u.key);
        return u.id() == MadeId(who, 0) && who != session::Self() ? who : kNobody;
    }
    void Look(const session::Update& u) {
        const PlayerId who = Whose(u);
        if (who == kNobody) return;
        if (u.removed) { others_.erase(who); return; }
        if (u.data.empty()) return;
        const std::string model(u.data[0].begin(), u.data[0].end());
        Remote& r = others_[who];
        if (bodies::FindKind(model) && model != r.model) { r.model = model; r.body.reset(); }
    }
    bool Mine(Frame& f) {
        f.ms = session::Up() ? session::Ms() : static_cast<double>(NowMs());
        f.area = g_world.area;
        // Who died lies there for the others too, until he is in the Seam (25 m above the ground) or in a scene of his own.
        const bool lies = g_world.phase == Phase::dead && !g_world.bit(6) && !g_world.bit(10) && !g_world.bit(20);
        // In a hot spring he sits undressed, and his body here has its suit on: nobody is better than that, and his name says where he is.
        // Who speaks to a hologram is in a scene, but one that the others look on: he stands before it.
        const bool talks = g_world.phase == Phase::cutscene && holograms::Talking();
        f.flags = g_world.in && (g_world.phase == Phase::world || lies || talks) && !g_world.bit(27) && (transfer::InSession() || !session::Up()) ? 1 : 0;
        if (!g_world.in || !bodies::Usable(g_world.entity)) { f.flags = 0; f.pose = pose_; return true; }
        const Transform t = At<Transform>(g_world.entity, 0xE8);
        std::copy(t.pos, t.pos + 3, f.pos);
        f.rot = pose::FromMatrix(t.rot);
        // Just before the Seam the game moves him to where he will come back: nobody carried the body there. A real fall is slower.
        if (!lies) lay_ms_ = 0, taken_ = false;
        else if (lay_ms_ > 0 && Distance(f.pos, lay_) > std::max(2.0, 0.04 * (f.ms - lay_ms_))) taken_ = true;
        if (lies) { lay_ms_ = f.ms; std::copy(f.pos, f.pos + 3, lay_); }
        if (taken_) f.flags = 0;
        if (bodies::OnFoot()) f.flags |= 2;
        if (u8* on = At<u8*>(g_world.entity, 0x80)) {
            Transform seat = At<Transform>(on, 0xE8);
            const i32 joint = VehicleOf(session::Self()) == on ? ride::SeatJoint(on) : -1;
            if (joint >= 0 && joint < 128 && ride::JointPlace(on, joint, seat.pos, seat.rot)) f.joint = static_cast<std::int8_t>(joint);
            ToSeat(f, t, seat);
        }
        if (!bodies::Local(pose_, serial_) && serial_ == 0) return false;
        f.pose = pose_;
        return true;
    }
    int Draw(PlayerId id, Remote& r) {
        Frame f;
        const bool have = session::Up() && Acting() && !r.frames.empty() && session::Ms() - r.frames.back().ms < kSilent && r.At(session::Ms() - r.delay, f);
        const double away = have ? Distance(f.pos, g_world.pos) : 0;
        // A terminal puts everybody at the same place: who uses it too would stand inside the local player, in the pictures of a delivery as well.
        const bool inside = g_world.bit(0) && away < 1;
        if (!have || !(f.flags & 1) || f.area != g_world.area || away > kDrawDistance || inside) { r.body.reset(); return 0; }
        return Put(r, f, id, r.delay);
    }
    // A guest arrives exactly where the host stands. The one with the higher number goes a step aside, at once and only then: who has
    // moved already is a player who walks, and two of them may stand as close as they like. A scene that they saw together leaves them like that too;
    // there the others may come out of it later than he.
    void StepAside() {
        if (!g_world.in || !session::GuestRole()) { came_ = 0; return; }
        const u64 now = NowMs();
        const beside::Point own{g_world.pos[0], g_world.pos[1], g_world.pos[2]};
        if (g_world.phase != Phase::world || !Acting() || !session::Up()) return;
        if (came_ != g_world.serial) { came_ = g_world.serial; came_ms_ = aside_ms_ = now; came_for_ = 15000; aside_tries_ = 0; came_at_ = own; }
        if (after_ != g_scene_over) { after_ = g_scene_over; came_ms_ = aside_ms_ = now; came_for_ = 60000; aside_tries_ = 0; came_at_ = own; }
        if (aside_tries_ >= 5 || now - came_ms_ > came_for_ || now < aside_ms_ || !bodies::OnFoot()) return;
        if (Distance(own.data(), came_at_.data()) > 0.4) { aside_tries_ = 5; return; }
        std::vector<beside::Point> others;
        int inside = 0;
        for (const auto& [id, r] : others_) {
            if (r.frames.empty() || !(r.frames.back().flags & 1) || r.frames.back().area != g_world.area) continue;
            const double* p = r.frames.back().pos;
            others.push_back({p[0], p[1], p[2]});
            inside += id < session::Self() && Distance(p, own.data()) < beside::kNear;
        }
        if (!inside) return;
        ++aside_tries_;
        aside_ms_ = now + 1000;
        Transform t = At<Transform>(g_world.entity, 0xE8);
        const auto line = [](const beside::Point& from, const beside::Point& to, beside::Hit& hit) {
            float normal[4]{};
            u32 material = 0, more = 0;
            u8 *entity = nullptr, *body = nullptr;
            i32 part = -1;
            if (!IntersectLine(from.data(), to.data(), kPlayer, g_world.entity, 1, 0, 0, hit.at.data(), normal, &material, &entity, &body, &part, &more)) return false;
            hit.up = normal[2];
            return true;
        };
        beside::Point to;
        const double right = std::atan2(t.rot[1], t.rot[0]);
        // The other guests who stand here step aside in this moment too, by the same rule and in the order of their numbers: their places are taken.
        for (int i = 1; i < inside; ++i) if (beside::Find(own, right, others, line, to)) others.push_back(to);
        if (!beside::Find(own, right, others, line, to)) { ++counters["no_room_beside"]; return; }
        Log("players: %.1f m aside, not into the one who stands there", Distance(own.data(), to.data()));
        std::copy(to.begin(), to.end(), t.pos);
        TeleportSam(g_world.player, &t, 0, nullptr, 0);
        came_at_ = to;
        ++counters["stepped_aside"];
    }
    // On a vehicle he belongs into the seat of the copy that is drawn here: that one follows its own table, a little ahead of his poses.
    static Transform Where(Remote& r, const Frame& f, PlayerId id) {
        Transform t = ToTransform(f);
        const u8* v = f.flags & 4 ? VehicleOf(id) : nullptr;
        if (!v || Distance(&At<double>(v, 0xE8), f.pos) > 15) { r.ride = nullptr; return t; }
        r.joint = f.joint;
        const Transform on = Mount(v, r.joint);
        std::copy(f.seat, f.seat + 3, r.seat);
        r.seat_rot = f.seat_rot;
        InSeat(r, on, t);
        // Its physics move it once more in this frame: about as far as last time. What is left of that is put right after them.
        const bool same = std::exchange(r.ride, v) == v && Distance(on.pos, r.ride_pos) < 5;
        if (same) for (int i = 0; i < 3; ++i) t.pos[i] += on.pos[i] - r.ride_pos[i];
        std::copy(on.pos, on.pos + 3, r.ride_pos);
        return t;
    }
    static Transform Mount(const u8* v, i32 joint) {
        Transform t = At<Transform>(v, 0xE8);
        ride::JointPlace(v, joint, t.pos, t.rot);
        return t;
    }
    static void InSeat(const Remote& r, const Transform& on, Transform& t) {
        float seat[9];
        pose::ToMatrix(r.seat_rot, seat);
        for (int i = 0; i < 3; ++i) {
            t.pos[i] = on.pos[i];
            for (int k = 0; k < 3; ++k) { t.pos[i] += r.seat[k] * on.rot[3 * k + i]; t.rot[3 * i + k] = seat[3 * i] * on.rot[k] + seat[3 * i + 1] * on.rot[3 + k] + seat[3 * i + 2] * on.rot[6 + k]; }
        }
    }
    // After the game's update, before the picture: into the seat where it is now.
    static void Sit(Remote& r, PlayerId id) {
        if (!r.ride || !r.body || !r.body->entity() || VehicleOf(id) != r.ride) return;
        Transform t = At<Transform>(r.body->entity(), 0xE8);
        InSeat(r, Mount(r.ride, r.joint), t);
        r.body->Place(t, false, false);
    }
    // Is he in his seat, as both are now?
    static void Measure(Remote& r, Remote::Held& held) {
        const u8* e = r.ride && r.body ? r.body->entity() : nullptr;
        if (!e) return;
        const Transform on = Mount(r.ride, r.joint), &is = At<Transform>(e, 0xE8);
        float d[3];
        double off = 0;
        for (int i = 0; i < 3; ++i) d[i] = static_cast<float>(is.pos[i] - on.pos[i]);
        for (int i = 0; i < 3; ++i) off += std::pow(Dot(d, on.rot + 3 * i) - r.seat[i], 2);
        off = std::sqrt(off);
        ++held.n;
        held.sum += off;
        held.most = std::max(held.most, off);
        held.speed = std::max(held.speed, static_cast<double>(At<float>(r.ride, 0x518)));
    }
    int Put(Remote& r, const Frame& f, PlayerId id, double late) {
        const bodies::Kind* k = bodies::FindKind(r.model);
        if (k && bodies::Want(*k) == bodies::Load::failed) k = bodies::FindKind("sam");   // better the wrong face than nobody
        if (!k) return 0;
        if (!r.body || &r.body->kind != k) {
            const u64 who = static_cast<u64>(id) + 1;
            // An identity is never used twice: the engine ends itself when two entities share one.
            r.body = std::make_unique<Body>(*k, Guid{0x5354320000000000ull | who << 16 | (++r.made & 0xFFFF), NowMs() << 8 | who});
            std::copy(f.pos, f.pos + 3, r.last_pos);
        }
        r.body->Show(f.pose);
        const Transform t = Where(r, f, id);
        const bool jump = Distance(t.pos, r.last_pos) > kJump;
        std::copy(t.pos, t.pos + 3, r.last_pos);
        if (!r.body->Place(t, jump, f.flags & 2)) return 0;
        players::Drawn d;
        d.id = id;
        d.serial = r.body->serial();
        d.entity = r.body->entity();
        d.model = k->name;
        d.late = late;
        d.foot = f.flags & 2;
        std::copy(t.pos, t.pos + 3, d.pos);
        if (!r.body->Head(d.head)) { std::copy(t.pos, t.pos + 3, d.head); d.head[2] += 1.7; }
        g_drawn.push_back(std::move(d));
        return 1;
    }
    // Test: the own Sam of a second ago, a step to the side.
    void Echo() {
        if (!echo_) return;
        if (!g_world.in) { echo_->body.reset(); echo_->frames.clear(); return; }
        Frame f;
        if (!Mine(f)) return;
        const double now = static_cast<double>(NowMs());
        f.ms = now;
        const Transform t = ToTransform(f);
        for (int i = 0; i < 3; ++i) f.pos[i] += t.rot[i] * echo_at_[0] + t.rot[3 + i] * echo_at_[1];
        if (echo_->frames.empty() || f.ms - echo_->frames.back().ms >= 33) echo_->Add(f, now);
        Frame old;
        if (echo_->At(now - 1000, old)) Put(*echo_, old, players::kEcho, 1000);
    }
    // Far players are sent less often, never not at all: with eight, the host passes on 49 of these streams. Network thread.
    float Relevance(PlayerId to, ObjKey key) {
        std::lock_guard l(places_mutex_);
        const auto a = places_.find(to), b = places_.find(MadeBy(key));
        if (a == places_.end() || b == places_.end()) return 1;
        if (a->second.area != b->second.area) return 0.1f;
        const double d = Distance(a->second.pos, b->second.pos);
        return static_cast<float>(std::clamp(50.0 / std::max(d, 1.0), 0.1, 1.0));
    }
    struct Spot { u16 area = 0; double pos[3]{}; };
    void Keep(PlayerId id, const Frame& f) {
        if (!session::Host()) return;
        std::lock_guard l(places_mutex_);
        Spot& s = places_[id];
        s.area = f.area;
        std::copy(f.pos, f.pos + 3, s.pos);
    }
    std::mutex places_mutex_;
    std::map<PlayerId, Spot> places_;

    std::map<PlayerId, Remote> others_;
    std::unique_ptr<Remote> echo_;
    float echo_at_[2]{1.5f, 0};
    pose::Pose pose_;
    u32 serial_ = 0;
    u64 next_ = 0;
    bool measures_ = false;
    double lay_[3]{}, lay_ms_ = 0;      // where the own body lay when it was last looked at; 0: he lives
    bool taken_ = false;                // and it lies there no more
    u32 came_ = 0;                      // the world he stepped aside in
    int aside_tries_ = 0;
    u64 came_ms_ = 0, came_for_ = 0, after_ = 0, aside_ms_ = 0;      // since when, for how long, after which scene
    beside::Point came_at_{};
} g_players;
}  // namespace

const std::vector<players::Drawn>& players::Bodies() { return g_drawn; }
} // namespace st2
