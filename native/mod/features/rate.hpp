// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// At most 20 a second of something, after a pause 20 at once.
#include <algorithm>

namespace st2 {

class Rate {
public:
    static constexpr int kPerSecond = 20;
    bool Take(double ms) {
        left_ = std::min<double>(kPerSecond, left_ + std::max(0.0, ms - last_) * kPerSecond / 1000);
        last_ = ms;
        if (left_ < 1) return false;
        --left_;
        return true;
    }
private:
    double left_ = kPerSecond, last_ = 0;
};

// So much at once, and after that so many a second: for what an honest player does seldom, but perhaps many times in a row.
class Allowance {
public:
    Allowance(double most, double per_second) : most_(most), per_second_(per_second), left_(most) {}
    bool Take(double ms) {
        if (last_ > 0) left_ = std::min(most_, left_ + std::max(0.0, ms - last_) * per_second_ / 1000);
        last_ = ms;
        if (left_ < 1) return false;
        --left_;
        return true;
    }
private:
    double most_, per_second_, left_, last_ = 0;
};

} // namespace st2
