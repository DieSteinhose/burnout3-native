// boost_music.h -- BOOST MUSIC (SETTINGS > AUDIO; Nova's idea, from Burnout 2): while the player boosts, the music gets
// fuller -- its bass and instruments come up. A filter on the music alone (the disc's EA TRAX voices in the SPU2 mixer,
// spu2_mixer_impl.cpp; the custom songs' frames, platform_rwa.cpp): a low shelf (+kShelfDb at kShelfHz), a presence peak
// (+kPeakDb at kPeakHz) and +kGainDb, each blended in by an amount that follows the boost (kAttack rising, kRelease
// falling). The output's limiter (the mixer's, audioq) keeps the sum from clipping. Host-only: nothing the game reads.
// While the amount is 0 and asked to stay 0 the frames pass through exactly (idle(): the callers then skip it).
#ifndef B3AUDIO_BOOST_MUSIC_H
#define B3AUDIO_BOOST_MUSIC_H

#include <cmath>

namespace b3audio {

class BoostMusic {
public:
    static constexpr double kRate = 48000.0;
    static constexpr double kShelfHz = 120.0, kShelfDb = 5.0;
    static constexpr double kPeakHz = 3000.0, kPeakDb = 2.0, kPeakQ = 0.8;
    static constexpr double kGainDb = 1.5;
    static constexpr double kAttack = 0.15, kRelease = 0.40;   // seconds to (about) 95 % of a change

    BoostMusic() {
        // RBJ cookbook biquads at kRate (the shelf with S = 1)
        const double pi = 3.14159265358979323846;
        {
            const double A = std::pow(10.0, kShelfDb / 40.0), w = 2 * pi * kShelfHz / kRate, cw = std::cos(w), sw = std::sin(w);
            const double alpha = sw / 2 * std::sqrt(2.0), sa = 2 * std::sqrt(A) * alpha;
            const double a0 = (A + 1) + (A - 1) * cw + sa;
            shelf_.b0 = A * ((A + 1) - (A - 1) * cw + sa) / a0;
            shelf_.b1 = 2 * A * ((A - 1) - (A + 1) * cw) / a0;
            shelf_.b2 = A * ((A + 1) - (A - 1) * cw - sa) / a0;
            shelf_.a1 = -2 * ((A - 1) + (A + 1) * cw) / a0;
            shelf_.a2 = ((A + 1) + (A - 1) * cw - sa) / a0;
        }
        {
            const double A = std::pow(10.0, kPeakDb / 40.0), w = 2 * pi * kPeakHz / kRate, cw = std::cos(w), sw = std::sin(w);
            const double alpha = sw / (2 * kPeakQ), a0 = 1 + alpha / A;
            peak_.b0 = (1 + alpha * A) / a0;
            peak_.b1 = -2 * cw / a0;
            peak_.b2 = (1 - alpha * A) / a0;
            peak_.a1 = -2 * cw / a0;
            peak_.a2 = (1 - alpha / A) / a0;
        }
        // one pole each way: 95 % of a step in kAttack / kRelease (three time constants)
        up_ = 1.0 - std::exp(-3.0 / (kAttack * kRate));
        down_ = 1.0 - std::exp(-3.0 / (kRelease * kRate));
        gain_ = std::pow(10.0, kGainDb / 20.0);
    }

    void set_target(double t) { target_ = t < 0 ? 0 : t > 1 ? 1 : t; }
    double target() const { return target_; }
    double amount() const { return amount_; }
    bool idle() const { return amount_ == 0.0 && target_ == 0.0; }

    // One stereo frame (any scale) in place. Idle: untouched, and the filters' states cleared.
    void step(double& l, double& r) {
        if (idle()) return;
        amount_ += (target_ - amount_) * (target_ > amount_ ? up_ : down_);
        if (target_ == 0.0 && amount_ < 1e-4) {   // back to idle: exactly the input from the next frame on
            amount_ = 0.0;
            shelf_.reset();
            peak_.reset();
        }
        const double a = amount_;
        const double sl = shelf_.run(0, l), sr = shelf_.run(1, r);
        const double pl = peak_.run(0, l), pr = peak_.run(1, r);
        const double g = 1.0 + a * (gain_ - 1.0);
        l = (l + a * ((sl - l) + (pl - l))) * g;
        r = (r + a * ((sr - r) + (pr - r))) * g;
    }

private:
    struct Biquad {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1[2] = {0, 0}, z2[2] = {0, 0};   // transposed direct form II, per channel
        double run(int c, double x) {
            const double y = b0 * x + z1[c];
            z1[c] = b1 * x - a1 * y + z2[c];
            z2[c] = b2 * x - a2 * y;
            return y;
        }
        void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
    };
    Biquad shelf_, peak_;
    double up_ = 0, down_ = 0, gain_ = 1;
    double target_ = 0, amount_ = 0;
};

}  // namespace b3audio

#endif
