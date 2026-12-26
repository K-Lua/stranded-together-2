#pragma once
// Characters the game can show, loaded and put into the world with an identity we choose. Knows the engine, not the session.
#include <atomic>
#include <memory>

#include "../bind.hpp"
#include "players_pose.hpp"
#include "players_solid.hpp"

namespace st2::bodies {

struct Kind {
    const char* name;
    Guid root, resource;       // what is loaded, and the character inside of it
    float legs;                // length of the legs, Sam = 1
};
const std::vector<Kind>& Kinds();
const Kind* FindKind(const std::string& name);

enum class Load { none, loading, ready, failed };
Load Want(const Kind& k);      // asks for it (again and again is fine) and says how far it is
std::string Why(const Kind& k);
void Forget();                 // the world is gone; loaded characters stay

#pragma pack(push, 4)
struct Transform { double pos[3]{}; float rot[9]{1, 0, 0, 0, 1, 0, 0, 0, 1}; float pad = 0; };   // the engine's WorldTransform
#pragma pack(pop)
static_assert(sizeof(Transform) == 64);

// One character in the world. All calls on the game's thread, except what Animate does.
class Body {
public:
    Body(const Kind& k, Guid id) : kind(k), id(id) {}
    ~Body() { Remove(); }
    Body(const Body&) = delete;
    // Spawns it when it is not there, moves it otherwise. False: not (yet) in the world.
    // `on_foot`: the player says that nothing carries him, no vehicle, no scene.
    bool Place(const Transform& t, bool jump, bool on_foot);
    void Show(const pose::Pose& p, const pose::Vec& hips_scale = {1, 1, 1});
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
    bool Adopt(u8* e);
    void Solid(const Transform& t, bool may);
    u8* entity_ = nullptr;
    u8* capsule_ = nullptr;         // its component; goes with the entity
    u8* info_ = nullptr;            // the engine's spawn request, while it is worked on
    u64 asked_ms_ = 0;
    u32 asked_world_ = 0;           // g_world.serial then
    u32 serial_ = 0;
    unsigned tries_ = 0, solid_tries_ = 0;
    solid::Rule rule_;
    solid::Speed speed_;
    std::atomic<u8*> model_{nullptr};
    SRWLOCK lock_ = SRWLOCK_INIT;   // pose_, between the game's thread and the animation's
    pose::Pose pose_;
    bool has_pose_ = false;
};

// A worn thing whose joints are posed as they are on the one who wears it. Lives as long as its entity may be animated; game thread.
class PosedPiece {
public:
    explicit PosedPiece(u8* model);
    ~PosedPiece();
    PosedPiece(const PosedPiece&) = delete;
    void Set(pose::PiecePose p);      // goes there smoothly, the first one at once
private:
    friend void AnimatedPiece(u8* model, float dt);
    void Write(u8* model, float dt);
    u8* const model_;
    SRWLOCK lock_ = SRWLOCK_INIT;
    pose::PiecePose want_;
    std::vector<pose::Joint> now_;
};
// The joints of a worn thing as they are now, and at rest. False: it has none.
bool JointsOf(u8* model, std::vector<pose::Joint>& now, const pose::Joint*& rest);

// References of a description we made: it never dies. The game counts in the low 22 bits only (0x140109d80); a higher bit is no reference at
// all, and the description goes with the first entity that lets go of it.
inline constexpr i32 kForever = 1 << 20;

bool Setup();                       // the one hook: the end of a character's animation
// The local Sam's pose as of his last animation.
void Observe(u8* entity);           // who that is, every frame (nullptr: nobody)
bool Local(pose::Pose& out, u32& serial);
bool Usable(u8* entity);            // in the world and not on its way out
bool OnFoot();                      // the local Sam walks about: no vehicle, ladder, rope, fall or scene has him

} // namespace st2::bodies
