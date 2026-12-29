// SPDX-License-Identifier: GPL-3.0-or-later
// The crushable metal round a car's rigid core. The model and its numbers are
// Jim Smith's (native/core/include/dh/damage/crumple.hpp in his version of the
// game, github.com/benzmac16v/demolition-hill, GPL-3.0-or-later).
//
// A rigid box stops dead in one physics step. Real sheet metal holds until it
// yields, then folds at a force that rises with how far it has folded, and
// springs back only a little: force per width of car = A + B x crush. The
// car's outline is ringed with nodes, each owning a strip of metal that follows
// that law and remembers how far it was crushed, so a crash takes a tenth of a
// second in place of a step, and a crushed nose stays short.
//
// Everything is in the car's space seen from above, metres.
#pragma once

#include <array>

namespace dh::port {

class Crumple {
public:
    enum Face { kFront, kRear, kLeft, kRight, kFaces };
    static constexpr int kPerFace = 5;
    static constexpr int kNodes = kFaces * kPerFace;

    // One face's metal, shared by its nodes.
    struct Law {
        double yield = 0.0;      // N, where it starts to fold
        double stiffness = 0.0;  // N per metre of crush after that
        double depth = 0.0;      // m of metal that can fold ahead of the rigid core
    };
    static const Law& law(int face);
    static int face_of(int node) { return node / kPerFace; }
    static int nodes_from(int face) { return face * kPerFace; }
    static bool is_end(int face) { return face == kFront || face == kRear; }

    Crumple() = default;
    Crumple(double half_width, double half_length);
    void reset();

    double half_width() const { return half_width_; }
    double half_length() const { return half_length_; }

    // Where a node sits on the undamaged outline: along its face, x for the
    // ends and z for the sides.
    double place(int node) const;
    // A spot of the metal that's a node's, `share` of the way across it, 0..1.
    // Half way to its neighbours, or to the corner.
    double across(int node, double share) const;
    int nearest(int face, double along) const;
    // How far the outline has moved in for good, m.
    double dent(int node) const;
    double dent_at(int face, double along) const;
    // The deepest dent on a face, as a share of what can fold.
    double crushed(int face) const;
    // Whether a node's strip has given all it has.
    bool folded_up(int node) const;

    // Pushes a node's strip in to `crush` metres from the undamaged outline and
    // returns the force it pushes back with, N. `closing`: how fast it's being
    // pushed in, m/s, negative while the two part. Unless it `yields`, the
    // metal only flexes.
    double press(int node, double crush, double closing, bool yields = true);

    // At least this share of a face is crushed, for a car that's told what
    // happened to it. Never straightens anything.
    void ensure_crushed(int face, double share);

private:
    double half(int face) const { return is_end(face) ? half_width_ : half_length_; }
    double step_of(int face, double along) const;  // 0 .. kPerFace - 1

    double half_width_ = 1.0, half_length_ = 2.7;
    // Furthest each strip has been pushed, past the part that springs back.
    std::array<double, kNodes> dent_{};
};

// Where a line first enters a car's outline as dented.
struct OutlineHit {
    bool hit = false;
    int face = 0;
    double along = 0.0;     // that face
    double fraction = 0.0;  // of the line, 0..1
};
// From (x0, z0) to (x1, z1), in that car's space. Nothing if it starts inside.
OutlineHit enter_outline(const Crumple& car, double x0, double z0, double x1, double z1);

}  // namespace dh::port
