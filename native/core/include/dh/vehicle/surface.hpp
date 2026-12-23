// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <vector>

namespace dh::vehicle {

// Ground materials a wheel can touch. Values are stored as metadata on
// colliders ("dh_surface"), so keep the numbering stable.
enum class Surface : int {
    LooseDirt = 0,
    PackedDirt = 1,
    Mud = 2,
    Grass = 3,
    Concrete = 4,
    Steel = 5,  // trailer deck
    Wood = 6,   // trailer ramp
    Asphalt = 7,
    Snow = 8,      // driven and packed down
    DeepSnow = 9,  // plowed aside, or lying where it fell
    Ice = 10,
    Count
};

struct SurfaceGrip {
    double mu;                  // peak friction coefficient
    double sliding;             // share of the peak left when fully sliding
    double slip_scale;          // >1 moves the grip peak to larger slip (loose surfaces)
    double plow;                // extra side force from shoving loose ground aside, per unit
                                // of load, once the tire travels sideways
    double rolling_resistance;  // coefficient of rolling resistance
};

// Grip table for a surface. Unknown values fall back to loose dirt.
SurfaceGrip surface_grip(int surface);

// Grip part-way between two surfaces (blend 0 = a, 1 = b).
SurfaceGrip blend_grip(const SurfaceGrip& a, const SurfaceGrip& b, double blend);

// What's underfoot at one spot. `surface` is the nearest named material (for
// sounds, dust and the HUD); `grip` is what the tire feels, faded smoothly
// where one material runs into the next.
struct GroundSample {
    int surface = static_cast<int>(Surface::PackedDirt);
    SurfaceGrip grip = surface_grip(static_cast<int>(Surface::PackedDirt));
};

// What an oval is covered with. Same order as OvalTrack.Paving.
enum class Paving : int {
    Clay = 0,     // packed groove, loose cushion, damp patches; grass inside
    Asphalt = 1,  // the same from wall to wall
    Snow = 2,     // packed groove, deep snow along the walls and inside, icy patches
    Count
};

// The ground of an oval track: two straights along z joined by half circles,
// centred on the origin. Clay is packed into a groove where the cars run and
// loose toward both walls, with damp patches left by the water truck; grass
// inside, gravel outside. Snow lies the same way, with ice for the damp
// patches. Lateral positions are metres from the centreline, + = outside.
struct OvalGround {
    double straight_length = 100.0;
    double turn_radius = 32.0;
    double half_width = 9.0;
    double groove_center = -2.16;
    double groove_half_width = 3.2;  // fully packed within this of the centre...
    double groove_fade = 2.9;        // ...and fully loose this much further out
    Paving paving = Paving::Clay;
    // How damp the clay (or icy the snow) is, 0..1: rows along the lap, columns from the inner
    // wall to the outer. Empty = dry everywhere.
    std::vector<float> damp;
    int damp_columns = 0;
    int damp_rows = 0;

    // Metres along the lap and off the centreline (same as OvalTrack.track_coords).
    void track_coords(double x, double z, double& along, double& lateral) const;
    double dampness(double along, double lateral) const;
    GroundSample sample(double x, double z) const;
};

}  // namespace dh::vehicle
