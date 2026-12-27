// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>
#include <vector>

#include "dh/port/oval_track.hpp"

namespace dh::port {

// The road course: straights and seven bends, two of them to the right. Its
// corners are those of Jim Smith's road course in Demolition Hill
// (game/scripts/track/race_track.gd, github.com/benzmac16v/demolition-hill,
// GPL-3.0-or-later). The racing line is worked out from them here.
//
// The other one is the long circuit of the arcade races, nearly four times as
// far round: his County Loop (game/assets/tracks/county_loop.json), squared up
// a little to have a straight for the grandstand.
//
// And there are those that players draw (own_track.hpp). They all set off along
// -z and go round anticlockwise, so outside is on the right.
class Road {
public:
    static constexpr int kCourse = 0, kCounty = 1, kOwn = 2;
    struct Corner {
        double x, z, radius;
    };
    // Put beside it by hand (OwnTrack::Prop): whatever else goes there makes way.
    struct Placed {
        int what;  // PropIs
        Vec3 at;   // on level ground
        double yaw;
        double radius;
    };
    static const Road& course(int which = kCourse);
    static std::shared_ptr<const Road> make(const std::vector<Corner>& corners, const Vec3& start, double width, double banking, int scenery, std::vector<Placed> placed = {});

    double lap() const { return lap_; }
    Vec3 point(double along, double lateral) const;  // on level ground
    TrackCoords coords(const Vec3& point) const;
    const std::vector<OvalTrack::Turn>& turns() const { return turns_; }

    // How much of its banking there is, 0..1, and which side's high: +1 = right.
    double banked(double along) const;
    double side(double along) const;
    // Of the bend this is in, or the one it leads to.
    double turn_side(double along) const;
    double to_turn(double along) const;  // m, 0 in one
    double radius(double along) const;   // m, of the centreline in that bend

    // The quickest way round: m off the centreline, and how much it bends
    // there, 1/m, + = to the left.
    double reach_ahead() const { return reach_ahead_; }  // m from the middle to the centreline's furthest point north or south
    double line(double along) const { return at(line_, along); }
    double bend(double along) const { return at(bend_, along); }

    // What a drawn one has worked out for whatever stands round it.
    int scenery() const { return scenery_; }
    double furthest_right() const { return furthest_right_; }  // m, of the centreline
    double stand_at() const { return stand_at_; }  // its z, along the first straight
    double stand_length() const { return stand_length_; }  // 0: there's no room for one
    const Vec3& wheel() const { return wheel_; }
    // The middle of the widest open ground inside, if it's wide enough for a farm.
    bool has_yard() const { return has_yard_; }
    const Vec3& yard() const { return yard_; }
    const std::vector<Placed>& placed() const { return placed_; }
    // Nothing of that stands within `radius` metres.
    bool clear(double x, double z, double radius) const;

private:
    struct Piece {
        double from, length;
        double side;  // 0 = straight
        double radius;
        Vec3 start, ahead, right, middle;
    };
    // Bends the same way that follow each other closely share a bank.
    struct Bank {
        double from, length, side, lead_in, lead_out, share;
    };
    Road(const std::vector<Corner>& corners, const Vec3& start, double most_off, double easy_ramp = 0.0);
    void find_line(double most_off);
    double at(const std::vector<double>& table, double along) const;
    const Bank& bank_near(double along, double& into) const;

    std::vector<Piece> pieces_;
    std::vector<OvalTrack::Turn> turns_;
    std::vector<Bank> banks_;
    std::vector<double> line_, bend_;  // about a metre apart
    double lap_ = 0.0;
    double reach_ahead_ = 0.0, furthest_right_ = 0.0;
    double stand_at_ = -8.0, stand_length_ = 50.0;
    int scenery_ = 0;
    Vec3 wheel_, yard_;
    bool has_yard_ = false;
    std::vector<Placed> placed_;
    void look_round(double width);
};

}  // namespace dh::port
