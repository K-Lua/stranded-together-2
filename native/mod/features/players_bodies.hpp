// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Characters the game can show, loaded and put into the world with an identity we choose. Knows the engine, not the session.
#include <atomic>
#include <memory>

#include "../bind.hpp"
#include "players_pose.hpp"
#include "players_solid.hpp"

namespace st2::bodies {

struct Kind {
    const char* name;          // as in characters.hpp
    Guid root, resource;       // what is loaded, and the character inside of it
    u8 covers = 0;             // kHat, kFace: the character's own things are there, Sam's would stick out of them
    pose::Vec head{};          // how far caps, masks and glasses, made for Sam's head, are moved on this one: right, forward, up
};
inline constexpr u8 kHat = 1, kFace = 2;
const std::vector<Kind>& Kinds();
const Kind* FindKind(const std::string& name);

enum class Load { none, loading, ready, failed };
Load Want(const Kind& k);      // asks for it and says how far it is. Again and again: a minute after the last time it is given back
std::string Why(const Kind& k);

#pragma pack(push, 4)
struct Transform { double pos[3]{}; float rot[9]{1, 0, 0, 0, 1, 0, 0, 0, 1}; float pad = 0; };   // the engine's WorldTransform
#pragma pack(pop)
static_assert(sizeof(Transform) == 64);

struct Wearer;
// One character in the world. All calls on the game's thread, except what Animate does.
class Body {
public:
    Body(const Kind& k, Guid id) : kind(k), id(id) {}
    ~Body() { Remove(); }
    Body(const Body&) = delete;
    // Spawns it when it is not there, moves it otherwise. False: not (yet) in the world, or not yet to be seen.
    // `on_foot`: the player says that nothing carries him, no vehicle, no scene.
    bool Place(const Transform& t, bool jump, bool on_foot);
    void Show(const pose::Pose& p);
    // Instead of both, for the one the local player sees as himself: it hangs on his Sam, goes where he goes and takes his pose of the
    // same update. Unseen until Display. False: not ready to be seen (yet). menu: not his own Sam but the one the game shows in its menus.
    bool Wear(u8* sam, bool menu = false);
    void Display(bool on);
    void Remove();
    u8* entity() const { return entity_; }
    bool Head(double out[3]) const;   // where the head is, by the pose shown last
    u32 serial() const { return serial_; }
    std::string Describe() const;

    const Kind& kind;
    const Guid id;
    std::atomic<u32> animated{0};   // times the pose was written
private:
    friend void Animated(u8* model, bool& mine);
    friend void OwnAnimated(Wearer& s, u8* model);
    void Face(bool on);
    bool Make(const Transform& t);  // one step on the way into the world. True: it is there now
    bool Adopt(u8* e);
    bool HangOn(u8* sam);
    void Fade(u8* sam);
    void Solid(const Transform& t, bool may);
    void MoveCapsule(const Transform& t);
    void PutAway();
    u8* entity_ = nullptr;
    u8* capsule_ = nullptr;         // its component; goes with the entity
    bool put_away_ = false;         // the capsule is at away_, not where the body is
    Transform away_;
    u8* info_ = nullptr;            // the engine's spawn request, while it is worked on
    u64 asked_ms_ = 0, there_ms_ = 0;
    u32 asked_world_ = 0;           // g_world.serial then
    u32 serial_ = 0;
    unsigned tries_ = 0, solid_tries_ = 0;
    solid::Rule rule_;
    solid::Speed speed_;
    std::atomic<u8*> model_{nullptr};
    SRWLOCK lock_ = SRWLOCK_INIT;   // pose_, between the game's thread and the animation's
    pose::Pose pose_;
    bool has_pose_ = false;
    bool fades_ = false;
    int worn_ = -1;                 // by the local Sam 0, by the one in the menus 1. Set before the body is in the table, never changed
    u32 followed_ = 0, followed_sam_ = 0;   // worn: `animated` when it last grew, and Sam's count then
    std::atomic<bool> seen_{false}; // worn: in Sam's place on the screen
    bool below_ = false;            // made below the ground and not yet brought up
    std::vector<Guid> hidden_;      // its face, until it moves
    std::vector<pose::Joint> rest_; // Sam's rest pose
    pose::Vec head_{};              // kind.head, seen from the head joint
    std::unique_ptr<pose::Fit> fit_;   // set before the first pose is written, never changed
};

struct JointPair { u8 own, body; };
// A worn thing whose joints are posed as they are on the one who wears it, or, with `from_body`, take over those of the body it hangs on
// (empty: it has the same 80). Lives as long as its entity may be animated; game thread.
class PosedPiece {
public:
    explicit PosedPiece(u8* model, const std::vector<JointPair>* from_body = nullptr);
    ~PosedPiece();
    PosedPiece(const PosedPiece&) = delete;
    void Set(pose::PiecePose p);      // goes there smoothly, the first one at once
private:
    friend void AnimatedPiece(u8* model, float dt);
    void Write(u8* model, float dt);
    void Follow(u8* model);
    u8* const model_;
    const bool follows_;
    std::vector<JointPair> map_;      // never changed
    SRWLOCK lock_ = SRWLOCK_INIT;
    pose::PiecePose want_;
    std::vector<pose::Joint> now_;
};
u8* SkeletonOf(u8* model);          // the whole one, with the joints its parts bring along
Guid JointName(u8* model, i32 joint);
// The joints of a worn thing as they are now, and at rest. False: it has none.
bool JointsOf(u8* model, std::vector<pose::Joint>& now, const pose::Joint*& rest);

// References of a description we made: it never dies. The game counts in the low 22 bits only (0x140109d80); a higher bit is no reference at
// all, and the description goes with the first entity that lets go of it.
inline constexpr i32 kForever = 1 << 20;
// An entity description of our own with these components of a real one. plain: any description of the engine's plain kind. nullptr: no memory.
u8* Describe(u8* plain, const Guid& id, const std::vector<u8*>& components);

bool Setup();                       // the one hook: the end of a character's animation
inline std::atomic<void (*)(u8* model)> g_on_animated{nullptr};   // told of all others too: neither the local Sam nor a player's body
// The local Sam's pose as of his last animation.
void Observe(u8* entity);           // who that is, every frame (nullptr: nobody)
bool Local(pose::Pose& out, u32& serial);
bool Usable(u8* entity);            // in the world and not on its way out
bool OnFoot();                      // the local Sam walks about: no vehicle, ladder, rope, fall or scene has him

} // namespace st2::bodies
