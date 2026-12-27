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

} // namespace st2
