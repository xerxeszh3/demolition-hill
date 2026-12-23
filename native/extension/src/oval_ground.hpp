// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include "dh/vehicle/surface.hpp"

namespace dh {

// Where the grip is on an oval track. Set as "dh_ground_map" metadata on the
// ground body; DHVehicle then asks it what each wheel stands on. Positions
// are in the body's own space.
class DHOvalGround : public godot::RefCounted {
    GDCLASS(DHOvalGround, godot::RefCounted)

public:
    void set_shape(double straight_length, double turn_radius, double track_width);
    // `center`, `half_width` and `fade` in metres (see dh::vehicle::OvalGround).
    void set_groove(double center, double half_width, double fade);
    // An OvalTrack.Paving (dh::vehicle::Paving).
    void set_paving(int paving);
    // Dampness (on snow: ice) 0..1, `columns` values from inner to outer wall per row.
    void set_damp_map(const godot::PackedFloat32Array& values, int columns);

    int get_surface(const godot::Vector3& position) const;
    double get_friction(const godot::Vector3& position) const;

    const vehicle::OvalGround& ground() const { return ground_; }

protected:
    static void _bind_methods();

private:
    vehicle::OvalGround ground_;
};

}  // namespace dh
