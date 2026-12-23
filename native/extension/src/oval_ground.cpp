// SPDX-License-Identifier: GPL-3.0-or-later
#include "oval_ground.hpp"

#include <algorithm>

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/error_macros.hpp>

using namespace godot;

namespace dh {

void DHOvalGround::set_shape(double straight_length, double turn_radius, double track_width) {
    ERR_FAIL_COND(!(straight_length >= 0.0) || !(turn_radius > 0.0) || !(track_width > 0.0));
    ground_.straight_length = straight_length;
    ground_.turn_radius = turn_radius;
    ground_.half_width = track_width * 0.5;
}

void DHOvalGround::set_groove(double center, double half_width, double fade) {
    ERR_FAIL_COND(!(half_width >= 0.0) || !(fade >= 0.0));
    ground_.groove_center = center;
    ground_.groove_half_width = half_width;
    ground_.groove_fade = fade;
}

void DHOvalGround::set_paving(int paving) {
    ERR_FAIL_INDEX(paving, static_cast<int>(vehicle::Paving::Count));
    ground_.paving = static_cast<vehicle::Paving>(paving);
}

void DHOvalGround::set_damp_map(const PackedFloat32Array& values, int columns) {
    ERR_FAIL_COND(columns < 1 || values.size() % columns != 0);
    ground_.damp.assign(values.ptr(), values.ptr() + values.size());
    for (float& v : ground_.damp) {
        v = v >= 0.0f ? std::min(v, 1.0f) : 0.0f;  // also clears NaN
    }
    ground_.damp_columns = columns;
    ground_.damp_rows = static_cast<int>(values.size() / columns);
}

int DHOvalGround::get_surface(const Vector3& position) const {
    return ground_.sample(position.x, position.z).surface;
}

double DHOvalGround::get_friction(const Vector3& position) const {
    return ground_.sample(position.x, position.z).grip.mu;
}

void DHOvalGround::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_shape", "straight_length", "turn_radius", "track_width"),
                         &DHOvalGround::set_shape);
    ClassDB::bind_method(D_METHOD("set_groove", "center", "half_width", "fade"), &DHOvalGround::set_groove);
    ClassDB::bind_method(D_METHOD("set_paving", "paving"), &DHOvalGround::set_paving);
    ClassDB::bind_method(D_METHOD("set_damp_map", "values", "columns"), &DHOvalGround::set_damp_map);
    ClassDB::bind_method(D_METHOD("get_surface", "position"), &DHOvalGround::get_surface);
    ClassDB::bind_method(D_METHOD("get_friction", "position"), &DHOvalGround::get_friction);
}

}  // namespace dh
