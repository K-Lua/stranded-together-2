// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The test with two windows (Debug page): host and guest on this PC, over the local line, both on copies. What the game does with
// [local] in st2.ini is in docs/architecture.md, "Two windows on one PC".
#include <array>
#include <string>

#include "session.hpp"
#include "status.hpp"

namespace st2 {

enum class Play { idle, starting, running, closed };

struct TestGame {
    Play play = Play::idle;
    LiveView live;
    std::string why;                    // the last start did not work, or the game ended by itself
};

// Where the saves of a picked folder are: itself, or the one below it with the newest save (<account>, <game's folder>\<account>).
fs::path FindSaveFolder(const fs::path& picked);

class LocalTest {
public:
    // Two instance folders, <root>\host and <root>\guest. `other`: for sandboxes when the paths get too long.
    LocalTest(fs::path root, fs::path other) : root_(std::move(root)), other_(std::move(other)) {}
    ~LocalTest();
    LocalTest(const LocalTest&) = delete;
    LocalTest& operator=(const LocalTest&) = delete;

    std::array<TestGame, 2> games;      // host, guest
    bool Running() const;               // or about to: the guest's game starts a little after the host's

    struct How {
        fs::path exe, documents;
        std::uint64_t steam_id = 0;
        std::string version;
        decltype(Settings::test) set;
    };
    bool Start(const How& how, std::string& error);
    void Look();                        // every second: starts the guest's game, reads what both say
    void Close();                       // ends the two processes that were started here, and no others
    bool Reset(std::string& error);     // the next start copies the saves again
    fs::path Folder(Role side) const { return root_ / (side == Role::host ? L"host" : L"guest"); }

private:
    bool CopySaves(const How& how, std::string& error);
    bool Launch(Role side, std::string& error);
    void Forget(int side);

    fs::path root_, other_, exe_;
    struct Process { void* handle = nullptr; std::uint32_t pid = 0; std::int64_t started = 0; };
    std::array<Process, 2> processes_;
    std::int64_t guest_at_ = 0;         // unix ms; 0: nothing to start
};

} // namespace st2
