# SPDX-License-Identifier: GPL-3.0-or-later
"""Fills Content/Art from unreal/Art and the Godot game's textures.

Run it once after building, and again when the art changes (from the repository's root):

    UnrealEditor-Cmd.exe <full path>/unreal/DemolitionHill.uproject -run=pythonscript
        -script=<full path>/unreal/Scripts/import_art.py -unattended -nosplash -AllowCommandletRendering

With -onlypeople it only sees to those who drive, with -onlycrowd to those who
watch, with -onlycars to what's on wheels, with -onlyland to what's round the tracks and with -onlyarcade to the arcade races' items. Nothing it makes is kept in git.
"""
import json
import os
import shutil

import unreal

UNREAL = os.path.abspath(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
TEXTURES = os.path.join(UNREAL, "..", "game", "assets", "textures")
SOUNDS = os.path.join(UNREAL, "..", "game", "assets", "audio")
CARS = ["Sedan", "Coupe", "Wagon", "Hatch", "Van", "Muscle", "Wheel", "Truck", "Trailer"]
SETS = ["muddytracks", "ground037", "ground112", "asphalt031", "concrete034", "grass004", "gravel043", "planks023a"]

assets = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
problems = []


def import_file(path, folder, name=""):
    task = unreal.AssetImportTask()
    task.filename = os.path.abspath(path)
    task.destination_path = folder
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.save = False
    tools.import_asset_tasks([task])
    if not task.imported_object_paths:
        problems.append("not imported: " + path)
    return list(task.imported_object_paths)


def texture(path, name, kind):
    """kind: color, normal or data."""
    import_file(path, "/Game/Art/Textures", name)
    asset = unreal.load_asset("/Game/Art/Textures/" + name)
    if asset is None:
        return None
    asset.set_editor_property("srgb", kind == "color")
    if kind == "normal":
        asset.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        asset.set_editor_property("flip_green_channel", True)  # made for OpenGL
    elif kind == "data":
        asset.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    elif kind == "four":  # of them, each on its own
        asset.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_BC7)
    elif kind == "table":  # numbers to look up, as they are
        asset.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_HDR_F32)
        asset.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        asset.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        asset.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        asset.set_editor_property("filter", unreal.TextureFilter.TF_BILINEAR)
        asset.set_editor_property("never_stream", True)
    assets.save_loaded_asset(asset)
    return asset


def weather():
    """What all materials ask about: the weather, and whether there's time for what only shows close by (ADHFair::Tick)."""
    path = "/Game/Art/Materials/Weather"
    if assets.does_asset_exist(path):
        collection = unreal.load_asset(path)
    else:
        collection = tools.create_asset("Weather", "/Game/Art/Materials", unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    has = list(collection.get_editor_property("scalar_parameters"))
    lacks = [(name, value) for name, value in (("Wet", 0.0), ("Fine", 1.0)) if name not in [str(one.get_editor_property("parameter_name")) for one in has]]
    for name, value in lacks:
        one = unreal.CollectionScalarParameter()
        one.set_editor_property("parameter_name", name)
        one.set_editor_property("default_value", value)
        has.append(one)
    if lacks:
        collection.set_editor_property("scalar_parameters", has)
        assets.save_loaded_asset(collection)
    return collection


class Graph:
    """A material whose maths is one block of HLSL."""

    def __init__(self, name, shading=None, **settings):
        path = "/Game/Art/Materials/" + name
        if assets.does_asset_exist(path):
            assets.delete_asset(path)
        self.name = name
        self.material = tools.create_asset(name, "/Game/Art/Materials", unreal.Material, unreal.MaterialFactoryNew())
        if shading is not None:
            self.material.set_editor_property("shading_model", shading)
        self.material.set_editor_property("used_with_nanite", True)
        self.material.set_editor_property("used_with_instanced_static_meshes", True)
        for key, value in settings.items():
            self.material.set_editor_property(key, value)
        self.inputs = []
        self.row = 0

    def node(self, kind, **properties):
        node = mel.create_material_expression(self.material, kind, -900, self.row)
        self.row += 220
        for key, value in properties.items():
            node.set_editor_property(key, value)
        return node

    def feed(self, name, node, output=""):
        self.inputs.append((name, node, output))

    def wet(self):
        self.feed("Wet", self.node(unreal.MaterialExpressionCollectionParameter, collection=weather(), parameter_name="Wet"))

    def fine(self):
        self.feed("Fine", self.node(unreal.MaterialExpressionCollectionParameter, collection=weather(), parameter_name="Fine"))

    def textures(self, **named):
        for name, asset in named.items():
            sampler = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
            if name.endswith("N"):
                sampler = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
            elif name in ("Moves", "Wear", "Bumps", "Lumps"):
                sampler = unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
            elif name.endswith("R") or name in ("Noise", "Damp", "Marks", "Ruts"):
                sampler = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS
            self.feed(name, self.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name=name, texture=asset, sampler_type=sampler))

    def finish(self, code, outputs):
        """outputs: name -> (type, material property). BaseColor comes back from the code itself."""
        # What isn't lit only glows.
        unlit = self.material.get_editor_property("shading_model") == unreal.MaterialShadingModel.MSM_UNLIT
        self.block(code, outputs, P.MP_EMISSIVE_COLOR if unlit else P.MP_BASE_COLOR)
        self.finish_only()
        return self.material

    def finish_only(self):
        for error in mel.recompile_material(self.material) or []:
            problems.append("%s: %s" % (self.name, error))
        assets.save_loaded_asset(self.material)

    def block(self, code, outputs, returned):
        """returned: the property, or the node, that what the code returns goes to. What moves the corners has to be a block of its own that returns it: Unreal
        leaves a block out, further outputs and all, wherever what it returns isn't used."""
        custom = mel.create_material_expression(self.material, unreal.MaterialExpressionCustom, -300, 0)
        custom.set_editor_property("description", self.name)
        custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        slots = []
        for name, _, _ in self.inputs:
            slot = unreal.CustomInput()
            slot.set_editor_property("input_name", name)
            slots.append(slot)
        custom.set_editor_property("inputs", slots)
        extra = []
        for name, (kind, _) in outputs.items():
            out = unreal.CustomOutput()
            out.set_editor_property("output_name", name)
            out.set_editor_property("output_type", kind)
            extra.append(out)
        custom.set_editor_property("additional_outputs", extra)
        custom.set_editor_property("code", code)
        for name, node, output in self.inputs:
            if not mel.connect_material_expressions(node, output, custom, name):
                problems.append("%s: input %s not connected" % (self.name, name))
        out = "return" if outputs else ""
        if not (mel.connect_material_property(custom, out, returned) if isinstance(returned, unreal.MaterialProperty) else mel.connect_material_expressions(custom, out, returned, "")):
            problems.append(self.name + ": what the code returns not connected")
        for name, (_, prop) in outputs.items():
            if not mel.connect_material_property(custom, name, prop):
                problems.append("%s: output %s not connected" % (self.name, name))


F1 = unreal.CustomMaterialOutputType.CMOT_FLOAT1
F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT3
P = unreal.MaterialProperty
SURFACE = {"Rough": (F1, P.MP_ROUGHNESS), "Spec": (F1, P.MP_SPECULAR), "Bump": (F3, P.MP_NORMAL)}

SAMPLE = """
#define TEX(T, At) Texture2DSample(T, T##Sampler, At)
#define BUMP(T, At) UnpackNormalMap(Texture2DSample(T, T##Sampler, At))
"""

# Rain (ADHGameMode sets Wet, 0 or 1): `ring`, how the surface of a puddle
# slopes where drops fall in, one after another in every little square.
RAIN = """
float2 ring = float2(0.0, 0.0);
float nearRain = saturate(1.5 - Depth / 2200.0) * Wet;
if (nearRain > 0.0)
{
    for (int drops = 0; drops < 3; ++drops)
    {
        float2 q = World.xy * 0.01 / (0.23 + 0.11 * drops) + drops * 7.31;
        float2 cell = floor(q);
        float own = frac(sin(dot(cell, float2(127.1, 311.7))) * 43758.5453);
        float clock = View.GameTime * (1.5 + own) + own * 17.0;
        float beat = frac(clock);
        float2 spot = frac(sin(float2(dot(cell, float2(269.5, 183.3)), dot(cell, float2(113.5, 271.9))) + floor(clock) * 1.7) * 43758.5453);
        float2 from = frac(q) - 0.25 - spot * 0.5;
        float r = length(from);
        float front = r - beat * 0.4;
        ring += from / max(r, 0.001) * sin(front * 60.0) * smoothstep(0.09, 0.0, abs(front)) * (1.0 - beat) * smoothstep(0.5, 0.4, r);
    }
    ring *= nearRain * 0.35;
}
"""

# Where old ruts run: `line_`, m across them, twice over with a `share` each, and
# `out_`, the way that counts. They follow the lap. In the arena nobody goes
# round, and every patch has the arcs of whoever slid through it: two layers of
# patches, each thinning out before it ends, so that nothing meets at an edge.
RUTS = """
float3 line_ = float3(across, 0.0, 0.0);
float2 share = float2(1.0, 0.0), out_[2] = {float2(1.0, 0.0), float2(1.0, 0.0)}, pivot[2] = {float2(0.0, 0.0), float2(0.0, 0.0)};
float2 own = float2(0.37, 0.37);
bool arena = Size.z > 0.5;
// In the arena there are more of them here than there, and shallower ones.
float macro = TEX(Noise, World.xy * 0.00011).r;
float worn2 = arena ? 0.1 + 0.6 * smoothstep(0.4, 0.62, macro) : 1.0;
if (arena)
{
    for (int k = 0; k < 2; ++k)
    {
        float2 q = float2(across + 0.31 * along, along - 0.31 * across) / 15.0 + k * 0.5 + 0.13;
        float2 cell = floor(q);
        float3 roll = frac(sin(float3(dot(cell, float2(127.1, 311.7)), dot(cell, float2(269.5, 183.3)), dot(cell, float2(113.5, 271.9))) + k * 5.7) * 43758.5453);
        float2 in_ = frac(q) - 0.5;
        share[k] = 0.02 + smoothstep(0.62, 0.12, length(in_)) * smoothstep(0.5, 0.36, max(abs(in_.x), abs(in_.y)));
        // Turned round a point somewhere beside the patch: tight, or nearly straight.
        float2 to = float2(cos(roll.x * 6.2832), sin(roll.x * 6.2832)) * (11.0 + 30.0 * roll.y);
        float2 here = float2(in_.x - 0.31 * in_.y, in_.y + 0.31 * in_.x) * 15.0 / 1.0961;
        pivot[k] = float2(across, along) - here + to;
        out_[k] = normalize(here - to);
        line_[k] = length(here - to);
        own[k] = roll.z;
    }
    share /= share.x + share.y;
}
"""

# The tyres' lines (ADHTrack::Marks): `press` -1 heaped up .. 1 deep, `slid`,
# `driven`, and `lean`, the slope of it all for the bump. Tread close by.
MARKS = """
// Size: how wide and long what's mapped is, m; and 1 for the arena, which is
// laid out from above rather than along a lap.
float2 markAt = float2(across, along) / Size.xy;
float2 dampAt = Size.z > 0.5 ? markAt : float2(Groove.x / 18.0, along / Size.y);
float3 mark = TEX(Marks, markAt).rgb;
float press = (mark.r - 0.502) * 2.0, slid = mark.g, driven = mark.b;
press *= step(0.012, abs(press));
float close = saturate(1.5 - Depth / 4000.0);
float2 texel = float2(0.0264, 0.0367) / Size.xy;
float2 lean = float2(
    TEX(Marks, markAt + float2(texel.x, 0.0)).r - TEX(Marks, markAt - float2(texel.x, 0.0)).r,
    TEX(Marks, markAt - float2(0.0, texel.y)).r - TEX(Marks, markAt + float2(0.0, texel.y)).r) * close;
float lug = abs(frac(across / 0.17) - 0.5) * 0.07;
float tread = cos((along + lug) * 6.2832 / 0.062) * saturate(press * 2.0) * (1.0 - slid) * saturate(1.3 - Depth / 1300.0);
lean.y += tread * 0.16;
"""

# The ground as the wheels have left it (dh::port::Ruts, drawn by ADHTrack):
# GROUND(X) is m above how it was built. The cars drive on just that.
GIVES = """
#define GROUND(X) ((0.50196 - Texture2DSampleLevel(Ruts, RutsSampler, (X) / Size.xy, 0).r) * 0.255)
"""
# `low`: m it's pressed in there; and what that does to `lean`. It has no
# smaller sizes to draw from, so far off it fades.
GIVEN = """
float low = 0.0;
float shown = saturate(2.0 - Depth / 6000.0);
[branch] if (shown > 0.0)
{
    float2 here_ = float2(across, along);
    low = -GROUND(here_) * shown;
    lean += float2(GROUND(here_ - float2(0.07, 0.0)) - GROUND(here_ + float2(0.07, 0.0)),
        (GROUND(here_ + float2(0.0, 0.25)) - GROUND(here_ - float2(0.0, 0.25))) * 0.28) / 0.14 * shown;
}
"""

# How deep the ground is, close by: the road is flat, and what's looked at is
# found where the line of sight goes into it: down in the ruts, and on the
# crumbs and tread that the tyres' own lines add to them.
# RISE(OUT, X): the ground's height there, m. `relief`: 1 close by .. 0.
# `shade`: what the ground's own bumps leave of the sun; `aside`: how far over that is on the map, m.
RELIEF = GIVES + """
float relief = Fine > 0.5 ? saturate(2.0 - Depth / 1500.0) : 0.0;
float shade = 1.0;
float2 aside = float2(0.0, 0.0);
[branch] if (relief > 0.0)
{
    #define RISE(OUT, X) { \
        float2 x_ = (X); \
        float m_ = (Texture2DSampleLevel(Marks, MarksSampler, x_ / Size.xy, 0).r - 0.502) * 2.0; \
        OUT = (GROUND(x_) - m_ * (m_ > 0.0 ? 0.008 : 0.022) \
            + (Texture2DSampleLevel(PackedR, PackedRSampler, x_ / 2.6, 2).b - 0.33) * 0.028) * relief; }
    float3 across_ = Parameters.TangentToWorld[0], up_ = Parameters.TangentToWorld[2];
    float3 along_ = cross(across_, up_);
    float3 sight = float3(dot(Parameters.CameraVector, across_), dot(Parameters.CameraVector, along_), max(dot(Parameters.CameraVector, up_), 0.14));
    sight.xy /= sight.z;
    float2 from_ = float2(across, along);
    const float top = 0.055, bottom = -0.13;
    const int steps = 12;
    // Another start in every pixel and frame leaves no layers.
    float down = (top - bottom) / steps;
    float level_ = top + down * InterleavedGradientNoise(Parameters.SvPosition.xy, View.StateFrameIndexMod8) * 0.5, above = 0.05, ground = 0.0;
    for (int k = 0; k < steps; ++k)
    {
        level_ -= down;
        RISE(ground, from_ + sight.xy * level_)
        if (ground >= level_)
        {
            break;
        }
        above = level_ - ground;
    }
    level_ += down * saturate((ground - level_) / max(ground - level_ + above, 0.0001));
    float2 moved = sight.xy * clamp(level_, bottom, top);
    // Towards the sun: whatever's higher than the light on its way.
    float3 sun = float3(dot(Sun, across_), dot(Sun, along_), dot(Sun, up_));
    if (sun.z > 0.03 && sun.z < 0.98)
    {
        float cover = 0.0;
        for (int k = 1; k <= 4; ++k)
        {
            float high_ = 0.014 * k;
            float there;
            RISE(there, from_ + moved + sun.xy / max(sun.z, 0.16) * high_)
            cover = max(cover, (there - level_ - high_) / (0.006 + 0.004 * k));
        }
        shade = 1.0 - 0.62 * saturate(cover) * relief;
    }
    across += moved.x;
    along += moved.y;
    line_.xy += arena ? float2(dot(moved, out_[0]), dot(moved, out_[1])) : moved.xx;
    aside = across_.xy * moved.x + along_.xy * moved.y;
}
"""

# The groove, cushion and damp patches of game/shaders/track_dirt.gdshader.
DIRT = SAMPLE + "float across = UV.x, along = UV.y;" + RUTS + """
float wander = arena ? 0.0 : (TEX(Noise, float2(along * 0.004, 0.37)).r - 0.5) * 3.0;
""" + RELIEF + MARKS + GIVEN + RAIN + """
float2 w = World.xy * 0.01 + aside;
float detail = TEX(Noise, w * 0.07 + float2(0.3, 0.7)).r;
float2 a = float2(across, along) / 2.6;
float2 b = float2(0.43 - across / 2.6 * 0.77, along / 2.6 * 0.77 + 0.31);
float turn = smoothstep(0.4, 0.6, detail);
float3 packed = lerp(TEX(PackedC, a).rgb, TEX(PackedC, b).rgb, turn);
float3 packedR = lerp(TEX(PackedR, a).rgb, TEX(PackedR, b).rgb, turn);
float3 nb = BUMP(PackedN, b);
float3 packedN = lerp(BUMP(PackedN, a), float3(-nb.x, nb.yz), turn);
packed = lerp(dot(packed, float3(0.3, 0.6, 0.1)).xxx, packed, 0.72) * float3(1.25, 1.2, 1.25);
float2 l = w / 2.3 + float2(0.17, 0.41);
float3 loose = lerp(TEX(LooseC, l).rgb, TEX(LooseC, l.yx * 0.61).rgb, turn);
float3 looseR = TEX(LooseR, l).rgb;
float3 looseN = BUMP(LooseN, l);

float u = Groove.x / 18.0;
float cushion = smoothstep(0.82, 0.98, u) + (1.0 - smoothstep(0.0, 0.06, u)) * 0.6;
float off = abs(u - 0.38) / 0.32 + (macro - 0.5) * 0.7;
float groove = saturate(1.0 - smoothstep(0.55, 1.05, off)) * (1.0 - cushion);
groove = saturate(groove + saturate(press) * 0.3);
// The higher grain wins where the two meet.
float mixed = saturate((groove - 0.5) * 2.2 + 0.5 + (packedR.b - looseR.b) * 0.7);
mixed = lerp(mixed, groove, abs(groove - 0.5) * 2.0);

// How high the ground is between ruts, 0..1, and which way it slopes.
#define DEEP(K, MORE) smoothstep(0.3, 0.7, TEX(Noise, arena ? float2((line_[K] + MORE) * 0.21, own[K] + across * 0.004) : float2((line_.x + MORE + wander) * 0.21, along * 0.0025)).r)
float rut = DEEP(0, 0.0);
float2 slope = out_[0] * (DEEP(0, 0.06) - rut) * share.x;
[branch] if (arena)
{
    float other = DEEP(1, 0.0);
    slope += out_[1] * (DEEP(1, 0.06) - other) * share.y;
    rut = rut * share.x + other * share.y;
}
slope *= worn2 * (1.0 - cushion) / 0.06 * 0.35;
// Mostly where the ground really is lower; the rest is what the grader left.
rut = saturate(lerp(lerp(0.5, rut, worn2), 0.62 - low * 9.0, 0.7 * shown));

float wet = TEX(Damp, dampAt).r;
wet = saturate(wet + (0.5 - rut) * 0.35 * step(0.02, wet));
float damp = saturate(groove * 0.62 * lerp(0.6, 1.0, macro) + wet * 0.55 + saturate(press) * 0.22);
float3 color = lerp(loose * float3(0.8, 0.68, 0.58), packed, mixed) * lerp(0.85, 1.12, macro);
float height = lerp(looseR.b, packedR.b, mixed);
color *= lerp(1.0, 0.52, damp) * lerp(0.76, 1.12, rut);
float rough = lerp(lerp(looseR.g, packedR.g, mixed), 0.42, damp * 0.75);
// Fresh lines: dark in the bottom, crumbs along the edges, scuffs where it slid.
color *= lerp(1.0, 0.7, saturate(press)) * lerp(1.0, 1.1, saturate(-press)) * (1.0 + slid * 0.2 * (1.0 - groove));
rough = lerp(rough, 0.6, saturate(press) * 0.4 * damp);
color *= shade;
float level = wet * 0.62 - (rut - 0.5) * 0.5 + press * 0.12 * step(0.02, wet);
float pooled = wet * smoothstep(level + 0.06, level - 0.1, height);
// Muddy water: what's under it hardly shows, and it lies still enough to mirror.
color = lerp(color, lerp(color * 0.4, float3(0.035, 0.022, 0.014), 0.5), pooled);
Rough = lerp(rough, 0.035, pooled);
Spec = lerp(0.3, 0.5, max(damp * 0.6, pooled));
float3 n = lerp(looseN, packedN, mixed);
n.xy = n.xy * lerp(1.3, 0.8, saturate(press)) - float2(slope.x, -slope.y) * 0.1 + lean * 0.9;
n.xy *= 1.0 - pooled * 0.94;
n.xy += ring * pooled;
Bump = normalize(n);

// Chalk squares across the start line.
float from = along > Size.y * 0.5 ? along - Size.y : along;
if (abs(from) < 1.0 && Size.z < 0.5)
{
    float2 cell = floor(float2(across, from + 1.0));
    float white = fmod(cell.x + cell.y, 2.0);
    float kept = smoothstep(0.42, 0.68, detail * 0.55 + height * 0.6);
    kept *= 1.0 - pooled * 0.8;
    color = lerp(color, lerp(float3(0.07, 0.06, 0.055), float3(0.78, 0.76, 0.7), white) * lerp(1.0, 0.6, Wet), kept * 0.9);
    Rough = lerp(Rough, lerp(0.95, 0.4, Wet), kept);
}
return color;
"""

# game/shaders/track_asphalt.gdshader: groove, seams, tar, paint, and rubber.
ASPHALT = SAMPLE + "float across = UV.x, along = UV.y;" + MARKS + RAIN + """
float2 w = World.xy * 0.01;
float macro = TEX(Noise, w * 0.011).r;
float detail = TEX(Noise, w * 0.07 + float2(0.3, 0.7)).r;
float turn = smoothstep(0.4, 0.6, detail);
float2 a = w / 3.0, b = w.yx / 3.0 * 0.73 + 0.31;
float3 color = lerp(TEX(BaseC, a).rgb, TEX(BaseC, b).rgb, turn) * float3(0.58, 0.58, 0.6) * lerp(0.75, 1.12, macro);
float3 orh = lerp(TEX(BaseR, a).rgb, TEX(BaseR, b).rgb, turn);
float3 n = lerp(BUMP(BaseN, a), BUMP(BaseN, b), turn);
float rough = saturate(orh.g * 1.05);
float u = Groove.x / 18.0;
float groove = 1.0 - smoothstep(0.35, 1.1, abs(u - 0.4) / 0.3 + (macro - 0.5) * 0.5);
color *= 1.0 - groove * 0.28;
rough -= groove * 0.04;
#define STRIPE(At, Wide) (1.0 - smoothstep(Wide * 0.5, Wide * 0.5 + 0.02 + Depth * 0.00001, abs(across - (At))))
float wander = (TEX(Noise, float2(along * 0.02, 0.61)).r - 0.5) * 0.5;
float seam = STRIPE(18.0 * 0.52 - wander, 0.05);
float field = abs(TEX(Noise, w * 0.031 + float2(0.13, 0.47)).r - 0.5);
float crack = (1.0 - smoothstep(0.0015, 0.004 + fwidth(field), field)) * smoothstep(0.55, 0.7, detail);
float tar = max(seam * 0.7, crack * 0.75);
color = lerp(color, 0.018, tar * 0.8);
rough = lerp(rough, 0.45, tar * 0.7);
float kept = smoothstep(0.2, 0.55, detail * 0.5 + (1.0 - orh.b) * 0.35 + 0.15 - slid * driven * 0.4);
color = lerp(color, float3(0.55, 0.34, 0.03), STRIPE(0.75, 0.16) * Groove.y * kept * 0.85);
color = lerp(color, float3(0.6, 0.6, 0.57), STRIPE(17.4, 0.16) * Groove.y * kept * 0.85);
float from = along > Size.y * 0.5 ? along - Size.y : along;
if (abs(from) < 1.0 && Size.z < 0.5)
{
    float2 cell = floor(float2(across, from + 1.0));
    color = lerp(color, lerp(0.03, float3(0.62, 0.62, 0.59), fmod(cell.x + cell.y, 2.0)), kept * 0.9);
}
float grit = (smoothstep(0.9, 1.0, u) + smoothstep(0.06, 0.0, u)) * smoothstep(0.35, 0.65, detail);
color = lerp(color, float3(0.2, 0.165, 0.13), grit * 0.55);
// Rubber fills the grain: black, and smoother than the road.
float rubber = saturate(slid * driven * 3.0) * lerp(0.75, 1.0, orh.b);
color = lerp(color, float3(0.008, 0.008, 0.009), rubber * 0.94);
rough = lerp(rough, 0.5, rubber * 0.7);
Rough = clamp(rough, 0.05, 1.0);
Spec = 0.3;
n.xy *= 0.8 * (1.0 - tar * 0.7) * (1.0 - rubber * 0.4);
// Wet: dark and shining all over, and a mirror where the water stands; where
// tyres have just run they push it aside.
float water = TEX(Damp, dampAt).r - driven * 0.05;
float pooled = Wet * smoothstep(0.62, 0.8, water + (0.5 - orh.b) * 0.22);
float film = Wet * lerp(0.8, 1.0, saturate(water * 1.4));
color *= lerp(1.0, 0.5, film) * lerp(1.0, 0.7, pooled);
Rough = lerp(lerp(Rough, 0.27 + orh.g * 0.12, film), 0.035, pooled);
Spec = lerp(lerp(Spec, 0.45, film), 0.5, pooled);
n.xy = n.xy * lerp(1.0, 0.55, film) * (1.0 - pooled * 0.97) + ring * max(pooled, 0.12 * film);
Bump = normalize(n);
return color;
"""

# game/shaders/include/snow.gdshaderinc: snow without photographs.
SNOW = SAMPLE + """
#define LUMP(At) (TEX(Noise, (At) * 0.13).r * 0.6 + TEX(Noise, (At) * 0.61 + 0.37).r * 0.28 + TEX(Noise, (At) * 2.3 + 0.11).r * 0.12)
#define GLINT(At) (step(0.985, frac(sin(dot(floor((At) * 70.0), float2(127.1, 311.7))) * 43758.5453)) \\
    * smoothstep(0.9, 1.0, frac(frac(sin(dot(floor((At) * 70.0), float2(127.1, 311.7))) * 43758.5453) * 57.0 + dot(Parameters.CameraVector, float3(9.0, 13.0, 11.0)))) \\
    * smoothstep(2200.0, 400.0, Depth))
float2 w = World.xy * 0.01;
float here = LUMP(w);
float2 lumps = float2(LUMP(w + float2(0.05, 0.0)) - here, LUMP(w + float2(0.0, 0.05)) - here);
float near = smoothstep(6000.0, 1500.0, Depth);
float3 white = float3(0.66, 0.7, 0.76);
float3 color = lerp(float3(0.47, 0.54, 0.66), white, smoothstep(0.36, 0.58, here));
"""

SNOW_GROUND = SNOW + """
Rough = 0.92;
Spec = 0.25;
// Lumps come in the world's axes; close enough to flat to bump directly.
Bump = normalize(float3(-lumps.y * 2.6 * near, lumps.x * 2.6 * near, 1.0));
Emit = float3(0.7, 0.8, 1.0) * GLINT(w) * 0.6 * GlintScale;
return color;
"""

# game/shaders/track_snow.gdshader: packed groove, deep snow by the walls, ice.
SNOW_TRACK = SNOW + "float across = UV.x, along = UV.y;" + RUTS + MARKS + GIVES + GIVEN + """
float u = Groove.x / 18.0;
float cushion = saturate(smoothstep(0.82, 0.98, u) + smoothstep(0.06, 0.0, u) * 0.6);
float off = abs(u - 0.38) / 0.32 + (macro - 0.5) * 0.5;
float packed = saturate((1.0 - smoothstep(0.55, 1.05, off)) * (1.0 - cushion) + saturate(press) * 0.55 + smoothstep(0.01, 0.06, low) * 0.5);
float ice = TEX(Damp, dampAt).r * (1.0 - cushion);
float wander = arena ? 0.0 : (TEX(Noise, float2(along * 0.006, 0.37)).r - 0.5) * 5.0;
#define DEEP(K, MORE) TEX(Noise, float2((line_[K] + wander + MORE) * 0.42, along * (arena ? 0.006 : 0.021) + own[K] - 0.37)).r
float rut = DEEP(0, 0.0);
float2 slope = out_[0] * (DEEP(0, 0.05) - rut) * share.x;
[branch] if (arena)
{
    float other = DEEP(1, 0.0);
    slope += out_[1] * (DEEP(1, 0.05) - other) * share.y;
    rut = rut * share.x + other * share.y;
}
float worn = smoothstep(0.35, 0.65, TEX(Noise, w * 0.045 + 0.6).r);
float3 packedSnow = lerp(float3(0.43, 0.47, 0.53), float3(0.56, 0.6, 0.66), smoothstep(0.38, 0.62, lerp(rut, here, 0.35 + 0.4 * worn)));
color = lerp(color, packedSnow * lerp(0.88, 1.06, macro), packed * 0.9);
float3 blueIce = lerp(float3(0.17, 0.27, 0.36), float3(0.32, 0.44, 0.53), smoothstep(0.3, 0.7, here));
color = lerp(color, blueIce, ice * 0.85);
// Tracks: greyer and a little brown in the bottom, clean snow heaped beside.
float deep = saturate(saturate(press) * 0.7 + low * 6.0) * (1.0 - ice * 0.6);
color *= lerp(float3(1.0, 1.0, 1.0), float3(0.6, 0.58, 0.57), deep);
color = lerp(color, white, saturate(-press) * 0.7);
color = lerp(color, white * 0.92, slid * driven * 0.35 * (1.0 - ice));
Rough = lerp(lerp(0.92, 0.6, packed), 0.13, ice * (1.0 - saturate(-press)));
Spec = lerp(0.25, 0.6, ice);
float from = along > Size.y * 0.5 ? along - Size.y : along;
if (abs(from) < 1.0 && Size.z < 0.5)
{
    float2 cell = floor(float2(across, from + 1.0));
    float kept = smoothstep(0.3, 0.55, here + 0.08 - abs(press) * 0.2);
    color = lerp(color, lerp(float3(0.5, 0.03, 0.03), float3(0.03, 0.27, 0.07), fmod(cell.x + cell.y, 2.0)), kept * 0.85);
}
float2 bump = lerp(-lumps.yx * float2(1.0, -1.0) * 2.6, float2(-slope.x, slope.y) * worn2 * 1.6 * (1.0 - worn * 0.6) - lumps.yx * float2(1.0, -1.0) * 0.9, packed);
Bump = normalize(float3(bump * (1.0 - ice * 0.85) * near + lean * 2.4, 1.0));
Emit = float3(0.7, 0.8, 1.0) * GLINT(w) * (1.0 - packed * 0.7) * 0.6 * GlintScale;
return color;
"""

# One texture set laid at two sizes so it doesn't repeat, tinted by big patches.
PLAIN = SAMPLE + RAIN + """
float2 w = %(uv)s;
float macro = TEX(Noise, World.xy * 0.00011).r;
float turn = smoothstep(0.4, 0.6, TEX(Noise, World.xy * 0.0007 + 0.3).r);
float2 a = w / %(tile)s, b = w.yx / %(tile)s * 0.73 + 0.31;
float3 color = lerp(TEX(BaseC, a).rgb, TEX(BaseC, b).rgb, turn);
float3 orh = lerp(TEX(BaseR, a).rgb, TEX(BaseR, b).rgb, turn);
Bump = normalize(lerp(BUMP(BaseN, a), BUMP(BaseN, b), turn));
Rough = %(rough)s;
Spec = 0.35;
// Rain runs off what's steep and stands in the hollows of what's level.
float level = saturate(Facing.z * 4.0 - 3.0);
float pooled = Wet * level * smoothstep(0.62, 0.8, TEX(Noise, World.xy * 0.0009 + 0.7).r + (0.5 - orh.b) * 0.12);
float film = Wet * lerp(0.45, 1.0, saturate(Facing.z));
color *= lerp(1.0, 0.55, film);
Rough = lerp(lerp(Rough, Rough * 0.5, film), 0.05, pooled);
Bump = normalize(float3(Bump.xy * (1.0 - pooled * 0.95) + ring * pooled, Bump.z));
return color * %(tint)s * lerp(0.75, 1.15, macro);
"""

# The walls: cast in lengths of 3 m, with what the rain and the cars leave on
# them, and a painted board here and there (paint_boards.py). UV: metres along and
# down. Face.x: how many boards' distances along, as one reads; Face.y: 1 on the
# side that faces the track.
BARRIER = SAMPLE + """
float along = UV.x, high = -UV.y;
float side = saturate(1.0 - Facing.z * 4.0), track = side * step(0.5, Face.y);
float macro = TEX(Noise, World.xy * 0.00011).r;
float2 a = UV / 2.4;
float3 orh = TEX(BaseR, a).rgb;
float3 color = TEX(BaseC, a).rgb * float3(0.82, 0.8, 0.76) * lerp(0.75, 1.15, macro);
Bump = BUMP(BaseN, a);
Rough = orh.g;
Spec = 0.35;
// Every length has dried a little differently.
float each = along / 3.0;
color *= 0.92 + 0.14 * frac(sin(floor(each) * 12.9898) * 43758.5453);
float px = Depth * 0.01 * 0.0011;
float joint = (0.5 - abs(frac(each) - 0.5)) * 3.0;
float gap = saturate((0.009 - joint) / max(px, 0.002) + 0.5) * saturate(0.012 / max(px, 0.0001));
float streaks = TEX(Noise, float2(along * 0.31, high * 0.035 + 0.2)).r;
float runs = smoothstep(0.5, 0.68, streaks) * smoothstep(0.0, 0.9, high) * side;
runs = max(runs, smoothstep(0.16, 0.0, joint) * 0.6 * side);
color *= lerp(1.0, 0.66, runs);
float2 ux = ddx(UV), uy = ddy(UV);  // not to be asked for within a branch
[branch] if (track > 0.5)
{
    float cell = floor(Face.x), pick = frac(sin(cell * 78.233 + 4.1) * 43758.5453);
    float2 on = float2((frac(Face.x) - 0.5) * 14.0 / 3.2 + 0.5, (0.97 - high) / 0.8);
    float2 within = step(abs(on - 0.5), 0.5);
    if (pick < 0.62 && within.x * within.y > 0.5)
    {
        float which = floor(pick / 0.62 * 8.0);
        float2 cut = float2(fmod(which, 2.0), floor(which * 0.5));
        float2 dx = ux * float2(0.5, 0.25) / float2(3.2, 0.8), dy = uy * float2(0.5, 0.25) / float2(3.2, 0.8);
        float3 paint = Texture2DSampleGrad(Boards, BoardsSampler, (cut + clamp(on, 0.012, 0.988)) * float2(0.5, 0.25), dx, dy).rgb;
        // It has come off where the concrete stands out, and where cars have been along it.
        float kept = smoothstep(0.3, 0.42, orh.b + 0.35 - 0.3 * smoothstep(0.55, 0.7, streaks));
        color = lerp(color, paint * lerp(1.0, 0.72, runs), kept * 0.93);
        Rough = lerp(Rough, 0.55, kept);
    }
    // Rubber and paint, at the height of tyres and bumpers.
    float2 rub = float2(along * 0.045, high * 1.7);
    float scuff = Texture2DSampleGrad(Noise, NoiseSampler, rub, ux * float2(0.045, 1.7), uy * float2(0.045, 1.7)).r;
    float where = Texture2DSampleGrad(Noise, NoiseSampler, float2(along * 0.011, 0.37), ux * 0.011, uy * 0.011).r;
    scuff = smoothstep(0.56, 0.66, scuff + (where - 0.5) * 0.5) * smoothstep(0.1, 0.28, high) * smoothstep(0.85, 0.6, high);
    color = lerp(color, float3(0.028, 0.026, 0.025), scuff * 0.72);
    Rough = lerp(Rough, 0.6, scuff * 0.6);
}
// What's thrown up from the ground, thickest at the foot.
float splash = side * smoothstep(0.75, 0.0, high + (streaks - 0.5) * 0.9 + (orh.b - 0.5) * 0.25);
color = lerp(color, float3(0.17, 0.13, 0.095), splash * 0.7);
Rough = lerp(Rough, 0.95, splash * 0.7);
color *= lerp(1.0, 0.22, gap);
float film = Wet * lerp(1.0, 0.45, side);
color *= lerp(1.0, 0.55, film);
Rough = lerp(Rough, Rough * 0.5, film);
return color;
"""

# Corrugated sheet, painted once (ADHFair::BuildGrandstand). Way: the slope's
# direction on the ground, which the grooves run along. The normal is the world's.
ROOF = SAMPLE + """
float2 way = normalize(Way.xy), across = float2(-way.y, way.x);
float s = dot(World.xy, across) * 0.01, t = dot(World.xy, way) * 0.01;
float3 n = normalize(Facing);
float px = Depth * 0.01 * 0.0011;
float seen = saturate(1.6 - fwidth(s) * 18.0) * step(0.5, abs(n.z));
float turn = s * 6.2832 / 0.2;
Bump = normalize(n + float3(across * cos(turn) * 0.75 * seen, 0.0));
float grime = TEX(Noise, float2(s * 0.17, t * 0.02)).r, macro = TEX(Noise, World.xy * 0.0006).r;
float sheet = s / 0.95;
float3 color = Way.z * float3(0.42, 0.085, 0.065) * (0.86 + 0.2 * frac(sin(floor(sheet) * 12.9898) * 43758.5453));
color *= lerp(1.0, 0.8 + 0.25 * sin(turn), seen);
// Laps between the sheets, with their screws, and rust that runs from them.
float lap = (0.5 - abs(frac(sheet) - 0.5)) * 0.95;
color *= 1.0 - 0.5 * saturate((0.012 - lap) / max(px, 0.004) + 0.5) * saturate(0.03 / max(px, 0.001));
float rust = smoothstep(0.56, 0.86, grime * 0.75 + macro * 0.35);
color = lerp(color, float3(0.16, 0.07, 0.035), rust * 0.75);
color *= lerp(0.72, 1.1, macro);
Rough = lerp(lerp(0.5, 0.9, rust), 0.3, Wet * saturate(n.z));
Spec = 0.4;
return color * lerp(1.0, 0.75, Wet * saturate(n.z));
"""

# Where grass is drier, from the noise at two sizes: the lawn and its blades agree.
DRIER = "float dry = smoothstep(0.5, 0.72, macro * 0.6 + middling * 0.4);\n"

# The infield: mown in stripes, dry in places, trodden bare along the wall, and
# with the wheel marks of whoever tows the wrecks out. Groove.x: m from the wall.
INFIELD = SAMPLE + RAIN + """
float2 w = World.xy * 0.01;
float macro = TEX(Noise, World.xy * 0.00011).r, middling = TEX(Noise, World.xy * 0.0007 + 0.3).r;
""" + DRIER + """
float turn = smoothstep(0.4, 0.6, middling);
float2 a = w / 2.5, b = w.yx / 2.5 * 0.73 + 0.31;
float3 grass = lerp(TEX(BaseC, a).rgb, TEX(BaseC, b).rgb, turn);
float3 orh = TEX(BaseR, a).rgb;
Bump = lerp(BUMP(BaseN, a), BUMP(BaseN, b), turn);
float stripe = clamp(sin(w.y * 6.2832 / 4.2) * 6.0, -1.0, 1.0) * smoothstep(12000.0, 5000.0, Depth);
float3 color = grass * float3(0.6, 0.63, 0.55) * lerp(0.72, 1.18, macro) * (1.0 + 0.07 * stripe);
color = lerp(color, dot(color, float3(0.3, 0.6, 0.1)) * float3(1.75, 1.35, 0.6), dry * 0.55);
float ruts = smoothstep(0.32, 0.12, min(abs(Groove.x - 4.3), abs(Groove.x - 5.9)) + (middling - 0.5) * 0.3) * smoothstep(0.44, 0.56, macro);
float trodden = max(smoothstep(2.4, 0.4, Groove.x + (middling - 0.5) * 5.0), ruts * 0.8);
trodden = saturate(trodden * 1.6 - orh.b * 0.8);
float2 dx = ddx(w) / 2.3, dy = ddy(w) / 2.3;
[branch] if (trodden > 0.01)
{
    color = lerp(color, Texture2DSampleGrad(LooseC, LooseCSampler, w / 2.3, dx, dy).rgb * float3(0.62, 0.52, 0.44), trodden);
}
Rough = 0.95;
Spec = 0.2;
// Wet grass is dark, and hardly glossier: every blade points another way. Water only stands where it's bare.
float pooled = Wet * smoothstep(0.73, 0.8, TEX(Noise, World.xy * 0.0019 + 0.7).r + trodden * 0.1 - orh.b * 0.08);
color *= lerp(1.0, 0.58, Wet) * lerp(1.0, 0.55, pooled);
Rough = lerp(lerp(Rough, 0.74, Wet), 0.05, pooled);
Spec = lerp(Spec, 0.5, pooled);
Bump = normalize(float3(Bump.xy * (1.0 - pooled * 0.95) + ring * pooled, Bump.z));
return color;
"""

# The tread of a set of tyres (dh::port::Tyres, 0 is the one in the picture),
# drawn where the picture has its own: across the top. The patterns are those of
# car_tire.gdshader in Jim Smith's Demolition Hill (GPL-3.0-or-later).
TREADS = """
float studs = 0.0, groove = 1.0;
if (Tread > 0.5 && UV.y < 0.176)
{
    #define RIDGE(X, GAP) (smoothstep((GAP) - soft, (GAP) + soft, X) * smoothstep((GAP) - soft, (GAP) + soft, 1.0 - (X)))
    float around = atan2(p.z, p.y) / 6.2832 + 0.5;
    float a = clamp(p.x / 0.118, -1.0, 1.0), side = a < 0.0 ? 0.0 : 1.0, b = abs(a);
    // Softer the further away, and then only its average.
    float soft = clamp(Depth * 0.00006, 0.03, 0.4);
    float shown = saturate(1.6 - Depth * 0.0009);
    float h = 1.0;
    if (Tread < 1.5)  // dirt: a grid of square blocks
    {
        h = RIDGE(frac(around * 34.0), 0.13) * RIDGE(frac(a * 2.5 + 0.5), 0.08);
    }
    else if (Tread < 2.5)  // mud: chevrons of tall lugs with wide gaps
    {
        h = RIDGE(frac(around * 17.0 + side * 0.5 - b * 0.7), 0.24) * smoothstep(0.02, 0.08, b);
    }
    else if (Tread > 3.5 && Tread < 4.5)  // rain: channels all the way round, and curved ones feeding them
    {
        h = smoothstep(0.05, 0.09, b) * smoothstep(0.05, 0.09, abs(b - 0.45)) * lerp(1.0, RIDGE(frac(around * 20.0 - b * b * 1.6), 0.1), smoothstep(0.08, 0.2, b));
    }
    else if (Tread > 4.5)  // snow: small blocks cut across, and steel studs
    {
        float row = floor(b * 3.0);
        h = RIDGE(frac(around * 44.0 + row * 0.5 + side * 0.25), 0.12) * RIDGE(frac(b * 3.0), 0.07);
        h *= 1.0 - 0.35 * smoothstep(0.6, 1.0, sin(around * 6.2832 * 176.0)) * saturate(1.3 - Depth * 0.002);
        float2 at = float2((frac(around * 22.0 + step(0.45, b) * 0.5) - 0.5) * 3.2, (abs(b - 0.45) - 0.24) * 3.6);
        studs = smoothstep(0.17, 0.12, length(at)) * shown;
    }
    float middle = Tread < 1.5 ? 0.6 : Tread < 2.5 ? 0.5 : Tread < 3.5 ? 1.0 : 0.75;
    float worn = 0.85 + 0.3 * fine;
    // Slicks have been scrubbed in: a little paler, with fine lines round them.
    float3 rubber = float3(0.021, 0.0205, 0.02) * worn;
    if (Tread > 2.5 && Tread < 3.5)
    {
        rubber *= 1.25 + 0.35 * (TEX(Noise, float2(a * 2.0, around * 0.6)).r - 0.5);
    }
    groove = lerp(middle, h, shown);
    color = lerp(float3(0.0025, 0.0025, 0.0025), rubber, groove);
}
"""

# How a car looks and wears. The pictures (wear_textures.py) go on it from
# whichever side it faces, blended by a dither, so they need no coordinates of
# the mesh's and nothing stretches as it folds. The slopes they bring turn the
# normal by way of the pixel's neighbours, so there are no tangents either.
PAINT = SAMPLE + """
float3 p = Local * 0.01;
float3 pX = ddx(p), pY = ddy(p);
float3 atX = ddx(World), atY = ddy(World);
float3 own = cross(pX, pY);
own = abs(own) / max(length(own), 1e-9);
float3 lean = own * own * own + (InterleavedGradientNoise(Parameters.SvPosition.xy, View.StateFrameIndexMod8) - 0.5) * float3(0.3, -0.3, 0.15);
// U goes along the car, or across where it faces ahead: as things scrape past.
float3 alongU = lean.y > max(lean.x, lean.z) ? float3(1.0, 0.0, 0.0) : float3(0.0, 1.0, 0.0);
float3 alongV = lean.z > max(lean.x, lean.y) ? float3(1.0, 0.0, 0.0) : float3(0.0, 0.0, 1.0);
float2 flat = float2(dot(p, alongU), dot(p, alongV)) + (p.x > 0.0 ? 0.37 : 0.0) * own.x;
float2 flatX = float2(dot(pX, alongU), dot(pX, alongV)), flatY = float2(dot(pY, alongU), dot(pY, alongV));
#define LAID(T, Often) Texture2DSampleGrad(T, T##Sampler, flat * (Often), flatX * (Often), flatY * (Often))
float4 wear = LAID(Wear, 1.1);  // chips, scratches, grime, mud
float4 broad = Fine > 0.5 ? LAID(Wear, 0.29) : wear;
float grime = broad.b, fine = wear.b;

// Damage: x bent (paint cracks, then flakes off), y rubbed bare along the side, and where it's folded sharply.
float2 hurt = Hurt * Worn;
float fold = Fold * Worn;
// How round it is here: edges lose their paint first. Nothing where there are no neighbours to ask.
float3 roundX = ddx(Facing), roundY = ddy(Facing);
float edge = saturate((dot(roundX, atX) + dot(roundY, atY)) * Side / max(dot(atX, atX) + dot(atY, atY), 1e-4) * 4.0 - 0.12);

// Dirt: r from its own wheels, g thrown at its nose by others, a whether it's snow.
float up = saturate(own.z * 1.6 - 0.6);
float low = %(low)s;
float nose = smoothstep(-1.2, 2.3, -p.y);
// The tyres throw it up behind themselves.
float2 arch = float2(abs(p.y) - 1.5, p.z + 0.36);
float behind = %(thrown)s * smoothstep(0.62, 0.36, length(arch * float2(p.y > 0.0 ? 0.75 : (arch.x < 0.0 ? 0.6 : 1.0), 1.0))) * smoothstep(0.35, -0.1, p.z);
float cover = saturate(Dirt.g * (0.12 + 0.75 * nose) * (1.0 - 0.4 * up) + Dirt.r * 0.3 * smoothstep(0.9, 0.0, p.z));
float caked = saturate(low * (0.35 + 0.5 * Dirt.r) + behind * (0.25 + 0.6 * Dirt.r) + cover * 0.42) * lerp(0.55, 1.35, broad.a) * %(sticks)s;
float over = wear.a - (1.0 - caked);
float mud = smoothstep(0.0, 0.08, over);
float thick = saturate(over * 3.5) * mud;
float film = saturate(0.03 + low * 0.3 + behind * 0.25 + up * 0.05 + (grime - 0.5) * 0.22 + Dirt.r * 0.22 + cover * 0.25) * %(dust)s;
film *= 1.0 - 0.8 * Wet;
float3 dustColor = lerp(float3(0.24, 0.175, 0.12), float3(0.6, 0.64, 0.7), Dirt.a);
// Dry and pale where it's thin. Whatever was on it before the snow is still mud.
float3 mudColor = lerp(lerp(float3(0.17, 0.12, 0.08), float3(0.075, 0.048, 0.03), saturate(thick * 1.6)) * (0.75 + 0.5 * fine), float3(0.58, 0.62, 0.69), Dirt.a * saturate(max(cover * 2.0, Dirt.r * 1.5)));

float3 color = %(base)s;
%(art)s
%(treads)s
float rough = %(rough)s, metal = %(metal)s, coat = 1.0, spec = 0.5;
%(finish)s
// Down to the primer, and through that to the steel, which rusts where it has been bare for long.
float going = saturate(hurt.x * 0.13 + fold * 0.5 + edge * %(edges)s) * Scars;
float flaked = smoothstep(0.0, 0.03, going - wear.r) * step(0.02, going);
float bare = smoothstep(0.0, 0.03, going * 0.72 - 0.02 - wear.r) * step(0.02, going);
float scrape = hurt.y * Scars;
float rubbed = smoothstep(0.0, 0.2, scrape * (0.75 + 0.5 * grime) - 0.62 + wear.g * 0.5);
flaked = max(flaked, smoothstep(0.0, 0.16, scrape * 0.85 - 0.3 + wear.g * 0.5));
bare = max(bare, rubbed);
float rust = saturate((broad.r - 0.72) * 4.0) * saturate(1.0 - scrape * 1.5) * 0.8;
// Paint crazes along the folds before it lets go.
float crazed = smoothstep(0.035, 0.0, abs(wear.r - going - 0.05)) * smoothstep(0.05, 0.3, hurt.x + fold) * Scars;
float3 steel = lerp(float3(0.46, 0.45, 0.44) * (0.8 + 0.3 * wear.g), float3(0.17, 0.062, 0.024) * (0.5 + fine), rust);

// The inside of a panel: primed, a mist of paint on it, stamped so that it's stiff.
float inside = step(Side, 0.0) * %(coated)s;
color = lerp(color, lerp(float3(0.05, 0.047, 0.044), color * 0.22 + 0.012, 0.65) * (0.6 + 0.8 * fine), inside);
color = lerp(color, float3(0.12, 0.05, 0.022) * (0.5 + fine), inside * saturate((broad.r - 0.7) * 3.0) * 0.8);
rough = lerp(rough, 0.62, inside);
metal *= 1.0 - inside;

color *= 1.0 - 0.6 * crazed;
color = lerp(color, float3(0.2, 0.165, 0.145) * (0.8 + 0.4 * fine), flaked);
color = lerp(color, steel, bare);
rough = lerp(lerp(rough, 0.8, flaked), lerp(0.36 + 0.2 * fine, 0.9, rust), bare);
metal = lerp(metal * (1.0 - flaked), 1.0 - rust, bare);
coat *= (1.0 - max(flaked, bare)) * (1.0 - inside);

// Soot out of a burning engine.
float3 engine = (p - float3(0.0, -1.75, 0.25)) * float3(0.75, 0.62, 0.9);
float soot = saturate(Soot * 1.8 * smoothstep(1.25, 0.25, length(engine) + (grime - 0.5) * 0.7));
color *= 1.0 - 0.9 * soot;
metal *= 1.0 - soot;
rough = lerp(rough, 0.92, soot);

color = lerp(color, dustColor, film * (0.75 + 0.25 * inside));
rough = lerp(rough, 0.8, film * saturate(0.25 + film));
metal *= 1.0 - 0.5 * film;
color = lerp(color, mudColor, mud);
rough = lerp(rough, lerp(0.95, 0.72, thick), mud);
metal *= 1.0 - mud;
// The road wipes a tyre's blocks and studs, not what's between them.
color *= lerp(0.3, 1.0, groove);
color = lerp(color, float3(0.5, 0.5, 0.52), studs * (1.0 - 0.4 * mud));
metal = max(metal, studs * (1.0 - mud));
rough = lerp(rough, 0.35, studs * (1.0 - mud));
// Rain: mud shines, and paint runs with it.
color *= lerp(1.0, 0.6, Wet * mud);
rough *= lerp(1.0, 0.45, Wet);

// How everything slopes, a metre per metre, both ways.
float2 slope = 0.0;
if (Fine > 0.5 && Depth < 4500.0)
{
    float near = saturate(1.6 - Depth / 2800.0);
    float4 bumps = LAID(Bumps, 0.62) - 0.5;
    slope = bumps.rg * %(wavy)s;
    float crushed = saturate(hurt.x * 0.9 + fold * 0.7) * Scars;
    if (crushed + inside > 0.02)
    {
        slope += (LAID(Bumps, 2.3).ba - 0.5) * (crushed * 0.95 + inside * 0.12);
    }
    slope *= 1.0 - thick;
    // Steps down through the paint, and up onto the mud: how high it is a millimetre further on.
    if (near > 0.0 && max(mud, flaked) > 0.0)
    {
        #define HIGH(W) (0.0006 * smoothstep(0.0, 0.08, (W).a + caked - 1.0) + 0.006 * saturate(((W).a + caked - 1.0) * 3.5) - 0.0004 * smoothstep(0.0, 0.03, going - (W).r))
        const float further = 0.0014;
        float4 nextU = Texture2DSampleGrad(Wear, WearSampler, (flat + float2(further, 0.0)) * 1.1, flatX * 1.1, flatY * 1.1);
        float4 nextV = Texture2DSampleGrad(Wear, WearSampler, (flat + float2(0.0, further)) * 1.1, flatX * 1.1, flatY * 1.1);
        slope += clamp((float2(HIGH(nextU), HIGH(nextV)) - HIGH(wear)) / further, -0.7, 0.7) * near;
    }
    %(carved)s
}
float3 facing = normalize(Facing) * Side;
float3 bump = alongU * slope.x + alongV * slope.y;
float3 acrossX = cross(atY, facing), acrossY = cross(facing, atX);
float turn = dot(atX, acrossX);
Bump = normalize(facing * max(abs(turn), 1e-9) - (turn < 0.0 ? -100.0 : 100.0) * (dot(bump, pX) * acrossX + dot(bump, pY) * acrossY));

Rough = rough;
Metal = metal;
Spec = lerp(spec, 0.25, max(mud, film));
%(coat)s
return color;
"""

# A tyre's blocks and studs, worked out rather than from a picture, so their
# slopes come from the pixels beside this one.
CARVED = """
    float height = groove * 0.004 + studs * 0.002;
    float down = flatX.x * flatY.y - flatX.y * flatY.x;
    float2 steps = float2(ddx(height), ddy(height));
    slope += clamp(float2(steps.x * flatY.y - steps.y * flatX.y, steps.y * flatX.x - steps.x * flatY.x) / (abs(down) < 1e-10 ? 1e10 : down), -0.4, 0.4) * near;
"""

# What a paint is like before anything happened to it. Blues, greens and purples
# have flakes of metal in them, reds and yellows of those days don't. The sun
# has been at whatever faces up.
FRESH = """
float flakes = saturate((max(color.g, color.b) - color.r * 0.75) * 8.0);
float faded = saturate(up * (0.2 + 1.1 * (grime - 0.3)));
float pale = dot(color, float3(0.3, 0.55, 0.15));
color = lerp(color, lerp(color, float3(pale, pale, pale), 0.3) * 1.15 + 0.012, faded);
color *= 0.92 + 0.16 * fine;
metal = flakes * 0.55;
rough = lerp(0.5, 0.36, flakes);
"""
COAT = """
Coat = coat * (1.0 - mud) * (1.0 - 0.5 * film) * (1.0 - soot);
CoatRough = saturate((0.045 + 0.2 * faded + 0.75 * film * film + 0.12 * film + 0.12 * wear.g * (0.3 + faded)) * lerp(1.0, 0.4, Wet));
"""
# Chrome and bright steel in the author's pictures: brighter, with pits of rust.
BRIGHT = """
float chrome = smoothstep(0.6, 0.85, metal) * smoothstep(0.55, 0.3, rough) * smoothstep(0.12, 0.3, dot(color, float3(0.33, 0.33, 0.33)));
float pitted = chrome * smoothstep(0.1, 0.04, wear.r + 0.12 * broad.b);
color = lerp(color, float3(0.62, 0.62, 0.61), chrome * 0.85);
rough = lerp(rough, 0.07 + 0.16 * grime * fine, chrome);
color = lerp(color, float3(0.13, 0.055, 0.025), pitted);
rough = lerp(rough, 0.85, pitted);
metal *= 1.0 - pitted;
"""


# A paint job, wrapped round the car from a flat sheet that DHMods draws: its
# left side, right side and top (dh/port/paint_sheet.hpp, which has the same
# shares; after car_paint.gdshaderinc of Jim Smith's Demolition Hill). Place:
# how long the car is, where its top is, how high it is, and how wide, in metres.
ART = """
if (Place.w > 0.0)
{
    float along = p.y / Place.x + 0.5;
    float down = clamp((Place.y - p.z) / Place.z, 0.004, 0.996);
    float across = clamp(p.x / Place.w + 0.5, 0.004, 0.996);
    bool onSide = abs(Normal.x) > 0.55;
    float2 at = onSide ? float2(along, (down + (p.x > 0.0 ? 1.0 : 0.0)) * 0.31) : float2(along, 0.62 + across * 0.38);
    // Slopes from before the choice, or there's a line where it changes.
    float2 dx = onSide ? float2(ddx(along), ddx(down) * 0.31) : float2(ddx(along), ddx(across) * 0.38);
    float2 dy = onSide ? float2(ddy(along), ddy(down) * 0.31) : float2(ddy(along), ddy(across) * 0.38);
    float4 art = Texture2DSampleGrad(Art, ArtSampler, clamp(at, 0.001, 0.999), dx, dy);
    color = lerp(color, art.rgb * Color.rgb, art.a);
}
"""

# A car's window: a little green, dusty, muddy, and cracked from a point on
# (UDHBodywork::Show): Crack how badly, From where we are from it, in metres.
GLASS = SAMPLE + """
float3 p = Local * 0.01;
float3 pX = ddx(p), pY = ddy(p);
float3 own = abs(cross(pX, pY));
bool ahead = own.x < max(own.y, own.z);  // the windscreen, or the back; else a side
#define ACROSS(V) (ahead ? float2((V).x, (V).z - (V).y * 0.5) : (V).yz)
float4 wear = Texture2DSampleGrad(Wear, WearSampler, ACROSS(p) * 1.3, ACROSS(pX) * 1.3, ACROSS(pY) * 1.3);
float grime = TEX(Noise, ACROSS(p) * 0.9).r;
float speck = wear.a;
float cover = saturate(Dirt.g * 0.8 + Dirt.r * 0.25);
float splat = smoothstep(0.0, 0.06, speck - 1.0 + cover * 0.3) * step(0.01, cover);
float dust = saturate(0.03 + (grime - 0.5) * 0.08 + Dirt.r * 0.1 + cover * 0.14);
float3 color = lerp(float3(0.26, 0.19, 0.13), float3(0.6, 0.64, 0.7), Dirt.a) * dust;
color = lerp(color, lerp(float3(0.10, 0.065, 0.04), float3(0.58, 0.62, 0.69), Dirt.a), splat * 0.93);
float film = lerp(dust, 1.0, splat * 0.93);

float cracks = 0.0;
if (Crack > 0.01)
{
    // Rays that wander, rings between them that don't quite meet, and crushed
    // white in the middle. Never thinner than a pixel: fainter instead.
    float r = length(From);
    float wander = (TEX(Noise, From * 0.35 + 0.21).r - 0.5) * 0.45;  // hardly: glass cracks nearly straight
    float pixel = max(Depth * 0.0000075, 0.0009);
    float turn = (atan2(From.y, From.x) / 6.2832 + 0.5) * 17.0 + wander * 1.1;
    float ray = floor(turn);
    float odd = frac(sin(ray * 12.9898) * 43758.5453);
    float reach = Crack * (0.35 + 1.5 * odd) * (1.0 + Crack);
    float away = abs(frac(turn) - 0.5) / 17.0 * 6.2832 * r;
    float lines = saturate(1.5 - away / pixel) * step(r, reach);
    float ring = (pow(r, 0.7) * 8.0 + odd * 0.7 + wander * 0.5);
    float across = abs(frac(ring) - 0.5) / 8.0 * 1.43 * pow(max(r, 0.01), 0.3);
    lines = max(lines, saturate(1.5 - across / pixel) * step(r, reach * 0.62) * step(0.25, frac(odd * 7.3 + floor(ring) * 0.37)));
    lines *= saturate(0.0014 / pixel + 0.25);
    float crushed = smoothstep(0.16 * Crack, 0.02, r + (speck - 0.5) * 0.12);
    float craze = smoothstep(0.6, 0.95, speck) * Crack * smoothstep(reach, 0.0, r) * 0.35;
    cracks = saturate(max(max(lines, crushed * 0.85), craze));
}
color = lerp(color, float3(0.62, 0.68, 0.67), cracks * 0.8);
film = lerp(film, 1.0, cracks * 0.8);

// Seen along it, it shows more of itself.
float along = 1.0 - saturate(abs(dot(normalize(Facing), Parameters.CameraVector)));
float tint = lerp(0.16, 0.45, pow(along, 4.0));
Opacity = 1.0 - (1.0 - tint) * (1.0 - film);
Rough = lerp(0.03, 0.65, saturate(film * 1.2));
Spec = lerp(1.0, 0.3, saturate(film * 1.2));
return color + float3(0.004, 0.009, 0.0075) * tint * (1.0 - film);
"""

# Dust, powder and smoke: one of four lumps (wear_textures.py), either way round,
# that frays as it ages. Its picture has the light coming from above, and the plane
# has up along y (DHSpray.cpp). Every copy brings its colour, strength, seed and age.
PUFF = SAMPLE + """
float2 p = Local.xy * 0.01;
float2 pick = frac(Seed * float2(7.31, 13.77));
float2 at = float2(frac(Seed * 29.3) > 0.5 ? p.x : -p.x, -p.y) + 0.5;
float4 lump = TEX(Lumps, (clamp(at, 0.004, 0.996) + floor(pick * 2.0)) * 0.5);
float n = TEX(Noise, at * 0.47 + Seed * 7.3 + float2(0.0, Age * 0.12)).r * 0.6 + TEX(Noise, at * 1.3 + Seed * 3.1).r * 0.4;
float body = saturate(lump.r * (1.25 - Age * 0.25) - smoothstep(0.62, 0.3, n) * (0.15 + Age * 0.75)) * smoothstep(0.5, 0.4, length(p));
Opacity = saturate(body * Strength * 1.6) * Fade * saturate(Depth / 180.0 - 0.4);
return Color * lerp(0.45, 1.25, lerp(lump.g, saturate(0.55 + p.y * 1.1), 0.4));
"""

# A headlamp's dipped beam (ADHCar): hardly anything above the horizon, and the
# brighter the nearer to it, so that the road is lit as far as near by. UV.x
# goes up across the cone, UV.y to the right.
BEAM = """
float2 p = (UV - 0.5) * 2.0 * 0.625;
float down = 0.07 - p.x;
float dipped = smoothstep(-0.006, 0.016, down) * pow(min(0.05 / max(down, 0.001), 1.0), 0.7);
float wide = exp(-p.y * p.y * 9.0);
float ribs = 0.9 + 0.1 * sin(p.y * 90.0);
return (dipped * ribs + 0.035) * wide * smoothstep(1.0, 0.85, length(p) / 0.625);
"""

# What rises from a cigarette or a cigar (UDHDriver): a strip 34 cm high that
# wavers, leans with the wind and always turns its wide side to the camera.
WISP_PLACE = """
float v = UV.y, t = View.GameTime;
float blown = saturate(length(Wind.xyz) / 26.0);
float2 drift = float2(sin(v * 5.1 - t * 1.9 + Seed * 40.0) + 0.5 * sin(v * 11.0 - t * 2.7 + Seed * 70.0),
                      cos(v * 4.3 - t * 1.6 + Seed * 90.0) + 0.5 * sin(v * 9.0 - t * 3.1 + Seed * 20.0)) * v * 2.4;
float high = 34.0 * (1.0 - 0.55 * blown);
float3 at = World - float3(0.0, 0.0, v * 34.0) + float3(drift, v * high) + Wind.xyz * pow(v, 1.2);
float3 side = normalize(cross(float3(Wind.xy, high + Wind.z), Eye - at));
return at + side * (UV.x * 2.0 - 1.0) * (0.35 + v * 3.2) - World;
"""
WISP_LOOK = SAMPLE + """
float v = UV.y, t = View.GameTime;
float n = TEX(Noise, float2(UV.x * 0.16 + Seed, v * 0.34 - t * 0.09)).r * 0.6 + TEX(Noise, float2(UV.x * 0.4 + Seed * 3.0, v * 0.7 - t * 0.17)).r * 0.4;
float across = 1.0 - abs(UV.x * 2.0 - 1.0);
// In strands rather than a cloud.
float strands = saturate(1.0 - abs(n - 0.5) * 5.0);
Opacity = saturate(Strength * smoothstep(0.0, 0.6, across) * smoothstep(0.0, 0.03, v) * pow(1.0 - v, 1.1) * lerp(1.0, 0.25 + strands * 1.4, saturate(v * 4.0)) * saturate(1.7 - Depth / 2000.0));
return float3(0.62, 0.64, 0.68);
"""

# The people of fit_drivers.py. The vertex colour darkens the inside of a mouth,
# tints a lock of hair, and has the colour and roughness of what they wear.
SKIN = SAMPLE + """
float3 skin = TEX(BaseC, UV).rgb * Color.rgb * 0.74;
float shine = TEX(Noise, UV * 9.0).r;
Rough = lerp(0.40, 0.62, shine);
Spec = 0.4;
Under = saturate(skin * float3(0.62, 0.22, 0.15));
Through = 0.85;
return skin;
"""
WORN = SAMPLE + "Rough = %s; Spec = %s; return TEX(BaseC, UV).rgb * Color.rgb;"
CLOTH = SAMPLE + "Bump = BUMP(BaseN, UV); Rough = 0.86; Spec = 0.25; return TEX(BaseC, UV).rgb;"
HAIR = SAMPLE + """
float4 hair = TEX(BaseC, UV);
// Fine ends come out of the noise, which the picture smooths over time.
Mask = hair.a > 0.18 + 0.5 * InterleavedGradientNoise(Parameters.SvPosition.xy, View.StateFrameIndexMod8) ? 1.0 : 0.0;
Rough = 0.48;
Spec = 0.35;
return hair.rgb * Color.rgb;
"""

# The crowd (fit_fans.py). MOVED looks up where a corner has got to: `at` and
# `facing`, metres with y up and -z ahead, from `p` and `n` at rest. Who: when
# and how easily they cheer, 0..1, and what they do meanwhile. Here: where they
# are, x and y in cm, and which way they're turned. They cheer in
# spells of about ten seconds, more of them the higher the Mood. Moves is all
# clips in a row, 65 moments each, the last the same as the first.
MOVED = """
#define MOMENT(X, Y) Moves.SampleLevel(MovesSampler, float2((X) / 650.0, ((Y) + 0.5) / 45.0), 0)
#define SPUN(Q, V) ((V) + 2.0 * cross((Q).xyz, cross((Q).xyz, V) + (Q).w * (V)))
#define DICE(A, B) frac(sin(dot(float2(A, B), float2(12.9898, 78.233))) * 43758.5453)
static const float Lasts[10] = {8.0, 9.0, 8.0, 3.4, 3.4, 2.4, 2.8, 3.6, 3.3, 8.0};
float3 p = Pos.xzy * 0.01, n = Rest.xzy;
float own = Who.x, still = Who.z;
float spell = 8.0 + 5.0 * DICE(own, 1.7);
float turns = Clock / spell + own * 19.0;
float since = frac(turns) * spell;
float calm = 0.06 + 0.86 * lerp(DICE(floor(turns), own * 31.0), Who.y, 0.35);
float up = smoothstep(0.0, 0.8, since) * smoothstep(0.0, 0.8, spell - since) * smoothstep(calm - 0.05, calm + 0.05, Mood);
// Who's on their feet anyway doesn't sit down to clap.
float first = still > 8.5 ? 4.0 : 3.0;
float cheer = first + floor(DICE(own * 57.0, floor(turns)) * (9.0 - first) * 0.999);
float pace = 0.9 + 0.2 * DICE(own, 5.1);
float xa = still * 65.0 + frac(Clock * pace / Lasts[int(still)] + own * 7.0) * 64.0 + 0.5;
float xb = cheer * 65.0 + frac(Clock * pace / Lasts[int(cheer)] + own * 7.0) * 64.0 + 0.5;
// Heads follow the cars, as far as necks go.
float2x2 turning = float2x2(cos(Here.z), sin(Here.z), -sin(Here.z), cos(Here.z));
float2 ahead = mul(float2(0.0, -1.0), turning), way = Focus.xy - Here.xy;
float2 flat = float2(dot(way, ahead), dot(way, float2(-ahead.y, ahead.x)));
float look = clamp(-atan2(flat.y, flat.x), -1.0, 1.0) * saturate(flat.x / 400.0 + 0.6) * 0.42;
float left = p.x < 0.0 ? 1.0 : 0.0;
float share[9] = {saturate(1.0 - LimbsA.x - LimbsA.y - LimbsB.x - LimbsB.y - LimbsC.x - LimbsC.y - LimbsD.x - LimbsD.y), LimbsA.x, LimbsA.y, LimbsB.x, LimbsB.y, LimbsC.x, LimbsC.y, LimbsD.x, LimbsD.y};
float3 at = 0.0, facing = 0.0;
float whole = 0.0;
[loop] for (int k = 0; k < 9; ++k)
{
    [branch] if (share[k] > 0.015)
    {
        float limb = k < 3 ? k : 3.0 + (k - 3) * 2.0 + left;
        float4 qa = MOMENT(xa, limb * 2.0), qb = MOMENT(xb, limb * 2.0);
        float4 q = normalize(lerp(qa, dot(qa, qb) < 0.0 ? -qb : qb, up));
        float3 joint = lerp(MOMENT(xa, limb * 2.0 + 1.0).xyz, MOMENT(xb, limb * 2.0 + 1.0).xyz, up);
        float3 from = p - MOMENT(0.5, 30.0 + limb).xyz;
        float3 to = SPUN(q, from), turned = SPUN(q, n);
        if (k == 2)
        {
            float4 y = float4(0.0, sin(look), 0.0, cos(look));
            to = SPUN(y, to);
            turned = SPUN(y, turned);
        }
        at += (to + joint) * share[k];
        facing += turned * share[k];
        whole += share[k];
    }
}
at /= max(whole, 0.01);
"""
FAN = SAMPLE + """
Rough = 0.8;
Spec = 0.3;
return TEX(BaseC, UV).rgb * Color.rgb * lerp(1.0, Tint, Alpha) * Shade;
"""
FAN_HAIR = SAMPLE + """
float4 hair = TEX(BaseC, UV);
Mask = hair.a > 0.18 + 0.5 * InterleavedGradientNoise(Parameters.SvPosition.xy, View.StateFrameIndexMod8) ? 1.0 : 0.0;
Rough = 0.5;
Spec = 0.3;
return hair.rgb * Color.rgb * Shade;
"""
EMBER = """
float draw = 0.65 + 0.35 * sin(View.GameTime * 1.7) * sin(View.GameTime * 0.53);
Emit = Color.rgb * 9.0 * draw;
Rough = 0.9;
return float3(0.05, 0.04, 0.035);
"""

# Falling snow and rain (ADHSnowfall). In metres, from the camera. Every flake has its
# place in a box of the world, and falls through it for ever; the quad is
# turned to the camera and drawn out the way the flake crosses the picture.
FLAKE = """
float3 base = float3(Place, More.x);
float seed = More.y, box = Box.x;
float3 fall = float3(float2(1.1, 0.5) * (0.6 + 0.8 * seed), -Fall * (1.0 + 0.8 * frac(seed * 7.13)));
float3 sway = 0.12 * Sway * float3(sin(Clock * (1.0 + seed) + seed * 40.0), cos(Clock * (1.2 + frac(seed * 3.7)) + seed * 70.0), 0.0);
float3 at = (frac(base + (fall * Clock + sway - Eye) / box) - 0.5) * box;
float away = max(length(at), 0.01);
float3 look = at / away;
float3 move = fall - Going;
move -= look * dot(move, look);
float pace = length(move);
float3 a = move / max(pace, 0.001);
float3 b = cross(look, a);
// Never thinner than a pixel, or they'd flicker: fainter instead.
float pixel = away * 2.0 / (ResolvedView.ViewToClip[1][1] * ResolvedView.ViewSizeAndInvSize.y);
float real = lerp(0.55, 1.0, frac(seed * 5.31)) * Size;
float wide = max(real, pixel * 0.9);
float reach = wide + pace * Shutter;
"""
FLAKE_PLACE = FLAKE + "return (at + a * Corner.x * reach + b * Corner.y * wide - (base - 0.5) * box) * 100.0;"
FLAKE_LOOK = FLAKE + """
float2 q = float2(max(abs(Corner.x) * reach - (reach - wide), 0.0) / wide, Corner.y);
float edge = (0.5 * box - max(max(abs(at.x), abs(at.y)), abs(at.z))) / (0.12 * box);
Opacity = saturate(1.6 - 1.6 * length(q)) * sqrt(real / wide) * pow(wide / reach, 0.4) * Dense * saturate(edge) * saturate((away - 1.0) / 3.0);
Emit = float3(0.86, 0.92, 1.0) * Glow;
return float3(0.86, 0.9, 0.95);
"""

# The nearest of the three flat ways to lay a picture on a box.
BOXED = "(abs(Facing.z) > 0.6 ? World.xy : (abs(Facing.x) > 0.6 ? World.yz : World.xz)) * 0.01"

# Every copy brings its own colour, roughness, metal and glow (ADHFair::FBatch).
PROPS = SAMPLE + """
float grime = TEX(Noise, (World.xy + World.z * 0.7) * 0.0031).r;
Rough = saturate(RoughIn + (grime - 0.5) * 0.25);
Metal = MetalIn;
Rough *= lerp(1.0, 0.45, Wet);
Emit = Color * Glow;
return Color * lerp(1.0, 0.75, Wet) * lerp(0.75, 1.1, grime) * (Glow > 0.2 ? 0.3 : 1.0);
"""

# Chain link: 16 cm diamonds of wire, thinning out to a haze where a wire is
# narrower than a pixel. UV in metres along and up.
FENCE = """
float px = Depth * 0.01 * 0.0011;
float2 p = float2(UV.x + UV.y, UV.x - UV.y) / 0.16;
float2 d = (0.5 - abs(frac(p) - 0.5)) * 0.16 / 1.414;
float2 wire = saturate((0.0032 - d) / max(px, 0.0001) + 0.5);
wire = lerp(wire, 0.057, saturate(px / 0.03));
float cover = max(wire.x, wire.y);
Mask = cover > InterleavedGradientNoise(Parameters.SvPosition.xy, View.StateFrameIndexMod8) ? 1.0 : 0.0;
Rough = 0.45;
Metal = 0.7;
return float3(0.5, 0.51, 0.52);
"""

# The Godot game's night sky, turned the same way, or a cloudy one (DHSky.cpp).
# Cloud: how small a copy of the picture to look at above the treetops, which leaves no stars.
SKY = {
    "cube": """
float3 d = -Parameters.CameraVector;
// The pictures have fields and trees of their own along the bottom: from there down it's the sky just above them.
float low = 5.0 * saturate((0.12 - d.z) / 0.035);  // blurred, or its stars would be streaks
d = normalize(float3(d.xy, max(d.z, 0.085)));
float3 clear = TextureCubeSampleLevel(Sky, SkySampler, float3(-d.y, d.x, d.z), low).rgb;
float3 dull = TextureCubeSampleLevel(Sky, SkySampler, float3(-d.y, d.x, d.z), Cloud).rgb;
return min(lerp(clear, dull, smoothstep(0.05, 0.16, d.z)), 60.0) * Energy * Tint.rgb;
""",
    "flat": """
float3 d = -Parameters.CameraVector;
// The pictures have fields and trees of their own along the bottom: from there down it's the sky just above them.
float low = 5.0 * saturate((0.12 - d.z) / 0.035);  // blurred, or its stars would be streaks
d = normalize(float3(d.xy, max(d.z, 0.085)));
float2 at = float2(frac(atan2(d.y, d.x) / 6.2831853), acos(clamp(d.z, -1.0, 1.0)) / 3.1415927);
float3 clear = Texture2DSampleLevel(Sky, SkySampler, at, low).rgb;
float3 dull = Texture2DSampleLevel(Sky, SkySampler, at, Cloud).rgb;
return min(lerp(clear, dull, smoothstep(0.05, 0.16, d.z)), 60.0) * Energy * Tint.rgb;
""",
}


def ground(name, base, noise, uv, tile, tint, rough="orh.g"):
    graph = Graph(name)
    graph.feed("Facing", graph.node(unreal.MaterialExpressionVertexNormalWS))
    graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition))
    graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
    graph.wet()
    graph.textures(BaseC=base[0], BaseN=base[1], BaseR=base[2], Noise=noise)
    graph.finish(PLAIN % {"uv": uv, "tile": tile, "tint": tint, "rough": rough}, SURFACE)


def barrier(base, noise):
    graph = Graph("M_Concrete")
    graph.feed("Facing", graph.node(unreal.MaterialExpressionVertexNormalWS))
    graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
    graph.feed("Face", graph.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=1))
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition))
    graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
    graph.wet()
    boards = texture(os.path.join(UNREAL, "Art", "boards.jpg"), "T_Boards", "color")
    graph.textures(BaseC=base[0], BaseN=base[1], BaseR=base[2], Noise=noise, Boards=boards)
    graph.finish(BARRIER, SURFACE)


def roof(noise):
    graph = Graph("M_Roof", tangent_space_normal=False)
    graph.feed("Facing", graph.node(unreal.MaterialExpressionVertexNormalWS))
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition))
    graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
    graph.feed("Way", graph.node(unreal.MaterialExpressionPerInstanceCustomData3Vector, data_index=0))
    graph.wet()
    graph.textures(Noise=noise)
    graph.finish(ROOF, SURFACE)


def infield(sets, noise):
    graph = Graph("M_Infield")
    graph.feed("Groove", graph.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=1))
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition))
    graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
    graph.wet()
    base = sets["grass004"]
    graph.textures(BaseC=base[0], BaseN=base[1], BaseR=base[2], LooseC=sets["ground112"][0], Noise=noise)
    graph.finish(INFIELD, SURFACE)


def track(name, base, noise, code, outputs=SURFACE, **more):
    graph = Graph(name)
    graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
    # Metres from the inside of the turn, fading to the middle over the crossing; where there are painted lines.
    graph.feed("Groove", graph.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=1))
    graph.feed("Size", graph.node(unreal.MaterialExpressionVectorParameter, parameter_name="Size", default_value=unreal.LinearColor(18.0, 401.06, 0.0, 0.0)))
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition))
    graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
    graph.wet()
    if base:
        graph.textures(BaseC=base[0], BaseN=base[1], BaseR=base[2])
    if "Emit" in outputs:
        graph.feed("GlintScale", graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="GlintScale", default_value=1.0))
    graph.textures(Noise=noise, **more)
    graph.finish(code, outputs)


def puff(noise):
    graph = Graph("M_Puff", blend_mode=unreal.BlendMode.BLEND_TRANSLUCENT, two_sided=True,
                  translucency_lighting_mode=unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    each = unreal.MaterialExpressionPerInstanceCustomData
    graph.feed("Local", graph.node(unreal.MaterialExpressionLocalPosition))
    graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
    graph.feed("Color", graph.node(unreal.MaterialExpressionPerInstanceCustomData3Vector, data_index=0))
    graph.feed("Strength", graph.node(each, data_index=3))
    graph.feed("Seed", graph.node(each, data_index=4))
    graph.feed("Age", graph.node(each, data_index=5))
    graph.feed("Fade", graph.node(unreal.MaterialExpressionDepthFade, fade_distance_default=35.0))
    graph.textures(Noise=noise, Lumps=texture(os.path.join(UNREAL, "Art", "wear", "puff.png"), "T_Puff", "four"))
    graph.finish(PUFF, {"Opacity": (F1, P.MP_OPACITY)})


def snowfall():
    graph = Graph("M_Snowfall", blend_mode=unreal.BlendMode.BLEND_TRANSLUCENT, two_sided=True,
                  translucency_lighting_mode=unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    for index, name in enumerate(["Place", "More", "Box", "Corner"]):
        graph.feed(name, graph.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=index))
    for name in ("Eye", "Going"):
        graph.feed(name, graph.node(unreal.MaterialExpressionVectorParameter, parameter_name=name, default_value=unreal.LinearColor(0, 0, 0, 0)))
    graph.feed("Clock", graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="Clock", default_value=0.0))
    for name, value in {"Size": 0.012, "Fall": 1.0, "Sway": 1.0, "Shutter": 0.004, "Dense": 1.0, "Glow": 0.0}.items():
        graph.feed(name, graph.node(unreal.MaterialExpressionScalarParameter, parameter_name=name, default_value=value))
    graph.block(FLAKE_PLACE, {}, P.MP_WORLD_POSITION_OFFSET)
    graph.finish(FLAKE_LOOK, {"Emit": (F3, P.MP_EMISSIVE_COLOR), "Opacity": (F1, P.MP_OPACITY)})


def wisp(noise):
    graph = Graph("M_Wisp", blend_mode=unreal.BlendMode.BLEND_TRANSLUCENT, two_sided=True,
                  translucency_lighting_mode=unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
    graph.feed("Seed", graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="Seed", default_value=0.0))
    graph.feed("Wind", graph.node(unreal.MaterialExpressionVectorParameter, parameter_name="Wind", default_value=unreal.LinearColor(0, 0, 0, 0)))
    look = list(graph.inputs)
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition, world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS))
    graph.feed("Eye", graph.node(unreal.MaterialExpressionCameraPositionWS))
    graph.block(WISP_PLACE, {}, P.MP_WORLD_POSITION_OFFSET)
    graph.inputs = look
    graph.feed("Strength", graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="Strength", default_value=0.34))
    graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
    graph.textures(Noise=noise)
    graph.finish(WISP_LOOK, {"Opacity": (F1, P.MP_OPACITY)})


def people(noise):
    """Whoever drives: a few meshes and three pictures each, and what they share."""
    there = os.path.join(UNREAL, "Art", "drivers")
    with open(os.path.join(there, "cast.json"), encoding="utf-8") as f:
        cast = json.load(f)
    lit = {"Rough": (F1, P.MP_ROUGHNESS), "Spec": (F1, P.MP_SPECULAR)}

    def load(name, kind, ending="jpg"):
        picture = texture(os.path.join(there, "%s.%s" % (name, ending)), "T_Driver_" + name, kind)
        # There at once: they'd be blurred for a second whenever somebody new comes into sight.
        picture.set_editor_property("never_stream", True)
        assets.save_loaded_asset(picture)
        return picture

    def stuff(name, code, outputs, shading=None, picture=None, normal=None, **settings):
        graph = Graph("M_Driver" + name, shading, two_sided=True, **settings)
        graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
        graph.feed("Color", graph.node(unreal.MaterialExpressionVertexColor))
        graph.feed("Alpha", graph.node(unreal.MaterialExpressionVertexColor), "A")
        if picture:
            graph.textures(BaseC=picture, Noise=noise)
        if normal:
            graph.textures(BaseN=normal)
        return graph.finish(code, outputs)

    first = next(iter(cast))
    gear, shoes = load("Gear", "color"), {name: load(name, "color") for name in sorted({p["shoes"] for p in cast.values()})}
    eyes = {name: load("eyes_" + name, "color") for name in sorted({p["eyes"] for p in cast.values()})}
    folds_of = {name: load(name + "_Normal", "normal") for name in sorted({p["outfit"] for p in cast.values()})}
    own = {who: {"Skin": load(who + "_Skin", "color"), "Clothes": load(who + "_Clothes", "color"), "Hair": load(who + "_Hair", "color", "png")} for who in cast}
    base = {
        "Skin": stuff("Skin", SKIN, dict(lit, Under=(F3, P.MP_SUBSURFACE_COLOR), Through=(F1, P.MP_OPACITY)), unreal.MaterialShadingModel.MSM_PREINTEGRATED_SKIN, picture=own[first]["Skin"]),
        "Clothes": stuff("Clothes", CLOTH, dict(lit, Bump=(F3, P.MP_NORMAL)), picture=own[first]["Clothes"], normal=folds_of[cast[first]["outfit"]]),
        "Hair": stuff("Hair", HAIR, dict(lit, Mask=(F1, P.MP_OPACITY_MASK)), picture=own[first]["Hair"], blend_mode=unreal.BlendMode.BLEND_MASKED),
        "Eyes": stuff("Eyes", WORN % ("0.07", "0.6"), lit, picture=eyes[cast[first]["eyes"]]),
        "Shoes": stuff("Shoes", WORN % ("0.6", "0.4"), lit, picture=shoes[cast[first]["shoes"]]),
        "Gear": stuff("Gear", WORN % ("Alpha", "0.5"), lit, picture=gear),
        "Ember": stuff("Ember", EMBER, {"Rough": (F1, P.MP_ROUGHNESS), "Emit": (F3, P.MP_EMISSIVE_COLOR)}),
    }

    def instance(slot, name, **pictures):
        path = "/Game/Art/Materials/MI_Driver%s_%s" % (slot, name)
        if assets.does_asset_exist(path):
            assets.delete_asset(path)
        made = tools.create_asset(path.split("/")[-1], "/Game/Art/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(made, base[slot])
        for key, picture in pictures.items():
            if not mel.set_material_instance_texture_parameter_value(made, key, picture):
                problems.append("%s: no picture %s to set" % (path, key))
        mel.update_material_instance(made)
        assets.save_loaded_asset(made)
        return made

    for who, has in cast.items():
        slots = dict(base, **{
            "Skin": instance("Skin", who, BaseC=own[who]["Skin"]),
            "Clothes": instance("Clothes", who, BaseC=own[who]["Clothes"], BaseN=folds_of[has["outfit"]]),
            "Hair": instance("Hair", who, BaseC=own[who]["Hair"]),
            "Eyes": instance("Eyes", who, BaseC=eyes[has["eyes"]]),
            "Shoes": instance("Shoes", who, BaseC=shoes[has["shoes"]]),
        })
        folder = "/Game/Art/Incoming/" + who
        import_file(os.path.join(there, who + ".glb"), folder)
        found = [a for a in assets.list_assets(folder, recursive=True) if isinstance(unreal.load_asset(a), unreal.StaticMesh)]
        if len(found) != 8:  # the body, the head and the left arm six times
            problems.append("%s: %d meshes in the file" % (who, len(found)))
        for path in found:
            target = "/Game/Art/Drivers/" + path.split(".")[-1]
            if assets.does_asset_exist(target):
                assets.delete_asset(target)
            assets.rename_asset(path.split(".")[0], target)
            mesh = unreal.load_asset(target)
            for index, slot in enumerate(mesh.get_editor_property("static_materials")):
                mesh.set_material(index, slots[str(slot.get_editor_property("material_slot_name"))])
            box = mesh.get_bounding_box()
            unreal.log("DHART %s size %s .. %s, triangles %d" % (target, box.min, box.max, mesh.get_num_triangles(0)))
            assets.save_loaded_asset(mesh)
    assets.delete_directory("/Game/Art/Incoming")


def crowd():
    """Whoever's on the grandstand: a mesh, two pictures and a table of movements each."""
    there = os.path.join(UNREAL, "Art", "fans")
    names = sorted(f[:-4] for f in os.listdir(there) if f.endswith(".glb"))
    own = {who: {"Fan": texture(os.path.join(there, who + ".jpg"), "T_" + who, "color"), "Hair": texture(os.path.join(there, who + "_Hair.png"), "T_%s_Hair" % who, "color"),
                 "Moves": texture(os.path.join(there, who + "_Moves.exr"), "T_%s_Moves" % who, "table")} for who in names}

    def stuff(name, code, outputs, picture, **settings):
        graph = Graph(name, tangent_space_normal=False, **settings)
        each = unreal.MaterialExpressionPerInstanceCustomData
        graph.feed("Pos", graph.node(unreal.MaterialExpressionPreSkinnedPosition))
        graph.feed("Rest", graph.node(unreal.MaterialExpressionPreSkinnedNormal))
        for k, limbs in enumerate(("LimbsA", "LimbsB", "LimbsC", "LimbsD")):
            graph.feed(limbs, graph.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=k + 1))
        graph.feed("Who", graph.node(unreal.MaterialExpressionPerInstanceCustomData3Vector, data_index=0))
        graph.feed("Clock", graph.node(unreal.MaterialExpressionTime))
        graph.feed("Mood", graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="Mood", default_value=0.15))
        graph.feed("Focus", graph.node(unreal.MaterialExpressionVectorParameter, parameter_name="Focus", default_value=unreal.LinearColor(0.0, 0.0, 0.0, 0.0)))
        graph.feed("Here", graph.node(unreal.MaterialExpressionPerInstanceCustomData3Vector, data_index=7))
        graph.textures(Moves=own[names[0]]["Moves"])
        # The meshes have z ahead for y, and look along -y.
        graph.block(MOVED + "return float3(mul((at - p).xz, turning), at.y - p.y) * 100.0;", {}, P.MP_WORLD_POSITION_OFFSET)
        handed = graph.node(unreal.MaterialExpressionVertexInterpolator)
        graph.block(MOVED + "return normalize(float3(mul(facing.xz, turning), facing.y) + float3(0.0, 0.0, 0.0001));", {}, handed)
        if not mel.connect_material_property(handed, "", P.MP_NORMAL):
            problems.append(name + ": normals not connected")
        graph.inputs = []
        graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
        graph.feed("Color", graph.node(unreal.MaterialExpressionVertexColor))
        graph.feed("Shade", graph.node(each, data_index=3, const_default_value=1.0))
        if name == "M_Fan":
            graph.feed("Alpha", graph.node(unreal.MaterialExpressionVertexColor), "A")
            graph.feed("Tint", graph.node(unreal.MaterialExpressionPerInstanceCustomData3Vector, data_index=4))
        graph.textures(BaseC=picture)
        return graph.finish(code, outputs)

    lit = {"Rough": (F1, P.MP_ROUGHNESS), "Spec": (F1, P.MP_SPECULAR)}
    base = {"Fan": stuff("M_Fan", FAN, lit, own[names[0]]["Fan"]),
            "Hair": stuff("M_FanHair", FAN_HAIR, dict(lit, Mask=(F1, P.MP_OPACITY_MASK)), own[names[0]]["Hair"], blend_mode=unreal.BlendMode.BLEND_MASKED, two_sided=True)}
    for who in names:
        slots = {}
        for slot in base:
            path = "/Game/Art/Materials/MI_%s_%s" % (who, slot)
            if assets.does_asset_exist(path):
                assets.delete_asset(path)
            made = tools.create_asset(path.split("/")[-1], "/Game/Art/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
            mel.set_material_instance_parent(made, base[slot])
            for key, picture in (("BaseC", own[who][slot]), ("Moves", own[who]["Moves"])):
                if not mel.set_material_instance_texture_parameter_value(made, key, picture):
                    problems.append("%s: no picture %s to set" % (path, key))
            mel.update_material_instance(made)
            assets.save_loaded_asset(made)
            slots[slot] = made
        import_file(os.path.join(there, who + ".glb"), "/Game/Art/Incoming/" + who)
        found = [a for a in assets.list_assets("/Game/Art/Incoming/" + who, recursive=True) if isinstance(unreal.load_asset(a), unreal.StaticMesh)]
        if len(found) != 1:
            problems.append("%s: %d meshes in the file" % (who, len(found)))
            continue
        target = "/Game/Art/Fans/" + who
        if assets.does_asset_exist(target):
            assets.delete_asset(target)
        assets.rename_asset(found[0].split(".")[0], target)
        mesh = unreal.load_asset(target)
        for index, slot in enumerate(mesh.get_editor_property("static_materials")):
            mesh.set_material(index, slots[str(slot.get_editor_property("material_slot_name"))])
        # Nanite only keeps four of the five texture coordinates.
        nanite = mesh.get_editor_property("nanite_settings")
        nanite.set_editor_property("enabled", False)
        mesh.set_editor_property("nanite_settings", nanite)
        # Rougher ones for those further away: how much is left, up to how tall on the screen.
        steps = unreal.StaticMeshReductionOptions()
        steps.set_editor_property("auto_compute_lod_screen_size", False)
        steps.set_editor_property("reduction_settings", [unreal.StaticMeshReductionSettings(share, size) for share, size in ((0.32, 1.0), (0.12, 0.40), (0.045, 0.17), (0.018, 0.075))])
        # There are no subsystems without the editor's window, but it does without one.
        if unreal.new_object(unreal.StaticMeshEditorSubsystem).set_lods_with_notification(mesh, steps, True) != 4:
            problems.append(who + ": not four levels of detail")
        # Arms go up and legs forward from where they are at rest.
        mesh.set_editor_property("positive_bounds_extension", unreal.Vector(30.0, 35.0, 65.0))
        mesh.set_editor_property("negative_bounds_extension", unreal.Vector(30.0, 55.0, 0.0))
        box = mesh.get_bounding_box()
        unreal.log("DHART %s size %s .. %s, triangles %s" % (target, box.min, box.max, [mesh.get_num_triangles(k) for k in range(mesh.get_num_lods())]))
        assets.save_loaded_asset(mesh)
    assets.delete_directory("/Game/Art/Incoming")


def beam():
    graph = Graph("M_Beam", material_domain=unreal.MaterialDomain.MD_LIGHT_FUNCTION)
    graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
    graph.block(BEAM.replace("return (", "return float3(1.0, 1.0, 1.0) * ("), {}, P.MP_EMISSIVE_COLOR)
    graph.finish_only()


def folds(graph):
    """Lets metal fold over a moment. UDHBodywork::Show puts it where it ends up,
    and how far each corner still was from there in the texture coordinates;
    Folding is how much of that is left."""
    def uv(index):
        return graph.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=index)
    whole = graph.node(unreal.MaterialExpressionAppendVector)
    up = graph.node(unreal.MaterialExpressionComponentMask, r=True, g=False, b=False, a=False)
    turned = graph.node(unreal.MaterialExpressionTransform, transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL,
                        transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    share = graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="Folding", default_value=0.0)
    left = graph.node(unreal.MaterialExpressionMultiply)
    for start, end, name in ((uv(2), whole, "A"), (uv(3), up, ""), (up, whole, "B"), (whole, turned, ""), (turned, left, "A"), (share, left, "B")):
        if not mel.connect_material_expressions(start, "", end, name):
            problems.append("%s: folding not connected at %s" % (graph.name, end.get_name()))
    if not mel.connect_material_property(left, "", P.MP_WORLD_POSITION_OFFSET):
        problems.append(graph.name + ": folding not connected")


def car_part(name, noise, tint, rough, metal, dust, coat=False, base="Color.rgb * Tint", scars=1.0, pictures=None, cut_out=False, treads=False, finish=""):
    """pictures: BaseC and, for occlusion, roughness and metal, BaseR.
    treads: it's a wheel, whose tyre comes in sets. finish: more HLSL on how it is when new."""
    settings = {"blend_mode": unreal.BlendMode.BLEND_MASKED} if cut_out else {}
    # What the block says of the normal is in the world's axes already.
    graph = Graph(name, unreal.MaterialShadingModel.MSM_CLEAR_COAT if coat else None, two_sided=True, tangent_space_normal=False, **settings)
    folds(graph)
    if pictures:
        graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
        graph.textures(**pictures)
    graph.feed("Side", graph.node(unreal.MaterialExpressionTwoSidedSign))
    graph.feed("Local", graph.node(unreal.MaterialExpressionLocalPosition))
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition))
    graph.feed("Facing", graph.node(unreal.MaterialExpressionVertexNormalWS))
    graph.feed("Color", graph.node(unreal.MaterialExpressionVertexColor))
    graph.feed("Tint", graph.node(unreal.MaterialExpressionVectorParameter, parameter_name="Tint", default_value=tint))
    graph.feed("Dirt", graph.node(unreal.MaterialExpressionVectorParameter, parameter_name="Dirt", default_value=unreal.LinearColor(0, 0, 0, 0)), "RGBA")
    graph.feed("Hurt", graph.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=1))
    fold = graph.node(unreal.MaterialExpressionComponentMask, r=False, g=True, b=False, a=False)
    if not mel.connect_material_expressions(graph.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=3), "", fold, ""):
        problems.append(name + ": where it's folded isn't connected")
    graph.feed("Fold", fold)
    graph.feed("Worn", graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="Worn", default_value=0.0))
    graph.feed("Soot", graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="Soot", default_value=0.0))
    graph.feed("Scars", graph.node(unreal.MaterialExpressionConstant, r=scars))
    graph.feed("Fine", if_fine(graph))
    graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
    if coat:
        graph.feed("Place", graph.node(unreal.MaterialExpressionVectorParameter, parameter_name="Place", default_value=unreal.LinearColor(0, 0, 0, 0)), "RGBA")
        turned = graph.node(unreal.MaterialExpressionTransform, transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                            transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
        if not mel.connect_material_expressions(graph.node(unreal.MaterialExpressionVertexNormalWS), "", turned, ""):
            problems.append(name + ": which way it faces isn't connected")
        graph.feed("Normal", turned)
        graph.textures(Art=unreal.load_asset("/Engine/EngineResources/DefaultTexture"))
    if treads:
        graph.feed("Tread", graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="Tread", default_value=0.0))
        graph.textures(Noise=noise)
    graph.wet()
    graph.textures(Wear=unreal.load_asset("/Game/Art/Textures/T_Wear"), Bumps=unreal.load_asset("/Game/Art/Textures/T_Bumps"))
    outputs = {"Rough": (F1, P.MP_ROUGHNESS), "Metal": (F1, P.MP_METALLIC), "Spec": (F1, P.MP_SPECULAR), "Bump": (F3, P.MP_NORMAL)}
    if coat:
        outputs["Coat"] = (F1, P.MP_CUSTOM_DATA0)
        outputs["CoatRough"] = (F1, P.MP_CUSTOM_DATA1)
    if cut_out:
        outputs["Mask"] = (F1, P.MP_OPACITY_MASK)
    return graph.finish(PAINT % {
        "treads": TREADS if treads else "float studs = 0.0, groove = 1.0;", "art": ART if coat else "", "rough": rough, "metal": metal, "dust": dust, "base": base, "coated": "1.0" if coat else "0.0",
        "finish": FRESH if coat else finish,
        # A wheel turns, so there's no low side to it: all round the tread, and out from the rim.
        "low": "0.75 * smoothstep(0.1, 0.36, length(p.yz))" if treads else "smoothstep(0.1 + Dirt.r * 0.4, -0.4 + Dirt.r * 0.2, p.z + (grime - 0.5) * 0.5)",
        "thrown": "0.0" if treads else "1.0", "sticks": "0.7" if treads else "1.0",
        "carved": CARVED if treads else "", "edges": "0.1" if coat else "0.05", "wavy": "0.075" if coat else "0.05",
        "coat": COAT if coat else "Mask = TEX(BaseC, UV).a > 0.4 ? 1.0 : 0.0;" if cut_out else "",
    }, outputs)


def if_fine(graph):
    """1, or 0 at the lowest quality, for which Unreal then leaves out what only 1 asks for."""
    which = graph.node(unreal.MaterialExpressionQualitySwitch)
    for value, name in ((1.0, "Default"), (0.0, "Low")):
        if not mel.connect_material_expressions(graph.node(unreal.MaterialExpressionConstant, r=value), "", which, name):
            problems.append("%s: quality %s not connected" % (graph.name, name))
    return which


def car_glass(noise):
    """Windows. What's mirrored in them shows however clear they are, so the
    colour comes ready mixed with how much it covers."""
    graph = Graph("M_CarGlass", two_sided=True, blend_mode=unreal.BlendMode.BLEND_ALPHA_COMPOSITE,
                  translucency_lighting_mode=unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    folds(graph)
    graph.feed("Local", graph.node(unreal.MaterialExpressionLocalPosition))
    graph.feed("Facing", graph.node(unreal.MaterialExpressionVertexNormalWS))
    graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
    graph.feed("Crack", graph.node(unreal.MaterialExpressionVertexColor), "R")
    graph.feed("From", graph.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=1))
    graph.feed("Dirt", graph.node(unreal.MaterialExpressionVectorParameter, parameter_name="Dirt", default_value=unreal.LinearColor(0, 0, 0, 0)), "RGBA")
    graph.textures(Noise=noise, Wear=unreal.load_asset("/Game/Art/Textures/T_Wear"))
    return graph.finish(GLASS, {"Rough": (F1, P.MP_ROUGHNESS), "Spec": (F1, P.MP_SPECULAR), "Opacity": (F1, P.MP_OPACITY)})


# Burn: how bright the left headlamp is, the right one, and the same behind.
BURN = "float burn = Local.y > 0.0 ? (Local.x < 0.0 ? Burn.z : Burn.w) : Local.x < 0.0 ? Burn.x : Burn.y; "


def burning(graph):
    folds(graph)
    graph.feed("Local", graph.node(unreal.MaterialExpressionLocalPosition))
    graph.feed("Burn", graph.node(unreal.MaterialExpressionVectorParameter, parameter_name="Burn", default_value=unreal.LinearColor(1, 1, 1, 1)), "RGBA")


def lamps(noise):
    graph = Graph("M_CarLamps")
    burning(graph)
    graph.feed("Color", graph.node(unreal.MaterialExpressionVertexColor))
    graph.feed("Glow", graph.node(unreal.MaterialExpressionVertexColor), "A")
    return graph.finish(BURN + "Rough = 0.1; Emit = Color.rgb * Glow * burn * 6.0; return Color.rgb * 0.35;",
                        {"Rough": (F1, P.MP_ROUGHNESS), "Emit": (F3, P.MP_EMISSIVE_COLOR)})


def lit_lamps(picture, name="M_CarLampsLit"):
    """Lamps with a picture of their glass; the vertex colour says how bright."""
    graph = Graph(name, two_sided=True)
    burning(graph)
    graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
    graph.feed("Color", graph.node(unreal.MaterialExpressionVertexColor))
    graph.feed("Glow", graph.node(unreal.MaterialExpressionVertexColor), "A")
    graph.textures(BaseC=picture)
    return graph.finish(SAMPLE + BURN + "float3 glass = TEX(BaseC, UV).rgb * Color.rgb; Rough = 0.08; "
                        # A bulb behind red glass, however pale that is in the picture.
                        "Emit = (Local.y > 0.0 ? float3(max(glass.r, 0.3), glass.g * 0.06, glass.b * 0.04) : glass) * Glow * burn * 5.0; return glass;",
                        {"Rough": (F1, P.MP_ROUGHNESS), "Emit": (F3, P.MP_EMISSIVE_COLOR)})


def pictures_of(noise, folder):
    """Makes materials from the pictures in a folder of unreal/Art."""
    def load(part, kind, ending):
        return texture(os.path.join(UNREAL, "Art", folder, "%s_%s.%s" % (part, kind, ending)), "T_%s_%s" % (folder, part) + ("_C" if kind == "color" else "_R"), "color" if kind == "color" else "data")

    def part(name, picture, dust, scars=0.3, orm=True, **more):
        pictures = {"BaseC": load(picture, "color", "jpg" if orm else "png")}
        if orm:
            pictures["BaseR"] = load(picture, "orm", "jpg")
        return car_part(name, noise, unreal.LinearColor(1, 1, 1), "TEX(BaseR, UV).g" if orm else "0.3", "TEX(BaseR, UV).b" if orm else more.pop("metal"), dust,
                        base="TEX(BaseC, UV).rgb" + (" * lerp(0.4, 1.0, TEX(BaseR, UV).r)" if orm else ""), scars=scars, pictures=pictures, finish=BRIGHT if orm else "", **more)
    return load, part


def car_slots(noise):
    """The slots of fit_car.py that bring pictures of their own."""
    load, part = pictures_of(noise, "zhabotinsky")
    return {
        # A longer name before the one it starts with.
        "FrameLight": part("M_CarFrameLight", "frame_light", "0.6"),
        "FrameDark": part("M_CarFrameDark", "frame_dark", "0.6"),
        "Frame": part("M_CarFrame", "frame", "0.6"),
        "SeatsDark": part("M_CarSeatsDark", "seats_dark", "0.5", scars=0.0),
        "Seats": part("M_CarSeats", "seats", "0.5", scars=0.0),
        "Wheel": part("M_CarWheel", "wheel", "0.6", scars=0.0, treads=True),
        "Plate": part("M_CarPlate", "plate", "0.6", orm=False, metal="0.0", cut_out=True),
        "Badge": part("M_CarBadge", "badge", "0.4", scars=0.0, orm=False, metal="0.7", cut_out=True),
        "LampsLit": lit_lamps(load("lights", "color", "jpg")),
    }


def trailer_slots(noise):
    """Those of fit_trailer.py."""
    load, part = pictures_of(noise, "trailer")
    return {
        "TrailerWood": part("M_TrailerWood", "wood", "0.5", scars=0.0),
        "TrailerFrame": part("M_TrailerFrame", "frame", "0.5", scars=0.0),
        "TrailerHitch": part("M_TrailerHitch", "hitch", "0.4", scars=0.0),
        "TrailerTread": part("M_TrailerTread", "tread", "0.4", scars=0.0),
        "TrailerLamp": lit_lamps(load("lamp", "color", "jpg"), "M_TrailerLamp"),
    }


def props(noise):
    graph = Graph("M_Props")
    each = unreal.MaterialExpressionPerInstanceCustomData
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition))
    graph.feed("Color", graph.node(unreal.MaterialExpressionPerInstanceCustomData3Vector, data_index=0))
    graph.feed("RoughIn", graph.node(each, data_index=3))
    graph.feed("MetalIn", graph.node(each, data_index=4))
    graph.feed("Glow", graph.node(each, data_index=5))
    graph.wet()
    graph.textures(Noise=noise)
    graph.finish(PROPS, {"Rough": (F1, P.MP_ROUGHNESS), "Metal": (F1, P.MP_METALLIC), "Emit": (F3, P.MP_EMISSIVE_COLOR)})


def fence():
    graph = Graph("M_Fence", blend_mode=unreal.BlendMode.BLEND_MASKED, two_sided=True)
    graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
    graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
    graph.finish(FENCE, {"Rough": (F1, P.MP_ROUGHNESS), "Metal": (F1, P.MP_METALLIC), "Mask": (F1, P.MP_OPACITY_MASK)})


def sky():
    def load(name, *path):
        import_file(os.path.join(UNREAL, *path), "/Game/Art/Textures", name)
        picture = unreal.load_asset("/Game/Art/Textures/" + name)
        if picture is not None:
            picture.set_editor_property("max_texture_size", 2048 if isinstance(picture, unreal.TextureCube) else 4096)
            assets.save_loaded_asset(picture)
        return picture

    load("T_CloudySky", "Art", "sky", "farmland_overcast_2k.hdr")
    picture = load("T_NightSky", "..", "game", "assets", "sky", "kloppenheim_02_4k.hdr")
    if picture is None:
        return
    cube = isinstance(picture, unreal.TextureCube)
    unreal.log("DHART sky came in as %s" % type(picture).__name__)
    graph = Graph("M_NightSky", unreal.MaterialShadingModel.MSM_UNLIT, is_sky=True, two_sided=True)
    graph.feed("Sky", graph.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="Sky", texture=picture,
                                 sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR))
    graph.feed("Energy", graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="Energy", default_value=0.2))
    graph.feed("Cloud", graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="Cloud", default_value=0.0))
    graph.feed("Tint", graph.node(unreal.MaterialExpressionVectorParameter, parameter_name="Tint", default_value=unreal.LinearColor(1, 1, 1, 1)))
    graph.finish(SKY["cube" if cube else "flat"], {})


def import_clod():
    import_file(os.path.join(UNREAL, "Art", "Clod.obj"), "/Game/Art/Incoming/Clod")
    meshes = [a for a in assets.list_assets("/Game/Art/Incoming/Clod", recursive=True) if isinstance(unreal.load_asset(a), unreal.StaticMesh)]
    if not meshes:
        problems.append("Clod: no mesh in the file")
        return
    if assets.does_asset_exist("/Game/Art/Cars/Clod"):
        assets.delete_asset("/Game/Art/Cars/Clod")
    assets.rename_asset(meshes[0].split(".")[0], "/Game/Art/Cars/Clod")
    box = unreal.load_asset("/Game/Art/Cars/Clod").get_bounding_box()
    unreal.log("DHART Clod size %s .. %s" % (box.min, box.max))
    assets.save_asset("/Game/Art/Cars/Clod")


def import_cars(slots):
    """Each file has the shell of a car and its loose pieces (export_cars.gd)."""
    for name in CARS:
        folder = "/Game/Art/Incoming/" + name
        import_file(os.path.join(UNREAL, "Art", name + ".glb"), folder)
        meshes = [a for a in assets.list_assets(folder, recursive=True) if isinstance(unreal.load_asset(a), unreal.StaticMesh)]
        if not meshes:
            problems.append("%s: no meshes in the file" % name)
        for path in meshes:
            label = path.split(".")[-1]
            if len(meshes) == 1:
                label = name
            target = "/Game/Art/Cars/" + label
            if assets.does_asset_exist(target):
                assets.delete_asset(target)
            assets.rename_asset(path.split(".")[0], target)
            mesh = unreal.load_asset(target)
            for index, slot in enumerate(mesh.get_editor_property("static_materials")):
                kind = str(slot.get_editor_property("material_slot_name"))
                material = next((m for key, m in slots.items() if kind.startswith(key)), None)
                if material is None:
                    problems.append("%s: no material for slot %s" % (label, kind))
                else:
                    mesh.set_material(index, material)
            # The game bends a copy of it, so it needs every triangle at hand.
            nanite = mesh.get_editor_property("nanite_settings")
            if label.endswith("_Glass"):
                nanite.set_editor_property("enabled", False)
            nanite.set_editor_property("fallback_target", unreal.NaniteFallbackTarget.PERCENT_TRIANGLES)
            nanite.set_editor_property("fallback_percent_triangles", 1.0)
            nanite.set_editor_property("fallback_relative_error", 0.0)
            mesh.set_editor_property("nanite_settings", nanite)
            mesh.set_editor_property("allow_cpu_access", True)
            box = mesh.get_bounding_box()
            unreal.log("DHART %s size %s .. %s, slots %d, triangles %d" % (label, box.min, box.max, len(mesh.get_editor_property("static_materials")), mesh.get_num_triangles(0)))
            assets.save_loaded_asset(mesh)
    assets.delete_directory("/Game/Art/Incoming")


# --- The landscapes (ADHLand) ----------------------------------------------------------

# What a copy of a thing is under snow: `lying`, how much of it.
LYING = "float lying = Snow * smoothstep(%s, %s, Facing.z + (TEX(Noise, World.xy * 0.004).r - 0.5) * 0.5);\n"
WHITE = "float3(0.6, 0.65, 0.72)"

# The ground, all of it. Its colours are on two maps, one of what's near and one
# of everything, made by the game from dh::port::Land; a third has how it slopes.
LAND = SNOW + RAIN + """
#define ROCK(At) (TEX(Noise, (At) * 0.0021).r * 0.5 + TEX(Noise, (At) * 0.013 + 0.31).r * 0.3 + TEX(Noise, (At) * 0.083 + 0.77).r * 0.2)
float2 at = float2(World.y, -World.x) * 0.01;  // the simulation's x and z
float high = World.z * 0.01;
float2 lean = TEX(Slope, at / (2.0 * Reach.y) + 0.5).rg * (255.0 / 127.0) - 1.0;
float3 up = Reach.z > 0.5 ? normalize(Facing) : normalize(float3(-lean.y, lean.x, sqrt(max(1.0 - dot(lean, lean), 0.01))));
float4 on = lerp(TEX(NearC, at / (2.0 * Reach.x) + 0.5), TEX(FarC, at / (2.0 * Reach.y) + 0.5), smoothstep(0.9, 0.99, max(abs(at.x), abs(at.y)) / Reach.x));
float macro = TEX(Noise, w * 0.011).r, middling = TEX(Noise, w * 0.06 + 0.2).r;

// Up close, what it's made of: pictures of grass and of gravel, for how much lighter or darker than on average.
float close = smoothstep(14000.0, 2500.0, Depth);
float turn = smoothstep(0.4, 0.6, TEX(Noise, w * 0.07 + 0.3).r);
float2 a = w / 2.3, b = w.yx / 2.3 * 0.73 + 0.31;
float3 grass = lerp(TEX(GrassC, a).rgb, TEX(GrassC, b).rgb, turn) / Texture2DSampleLevel(GrassC, GrassCSampler, a, 12).rgb;
float3 grit = lerp(TEX(GritC, a).rgb, TEX(GritC, b).rgb, turn) / Texture2DSampleLevel(GritC, GritCSampler, a, 12).rgb;
float3 fine = lerp(grass, grit, on.a);
color = on.rgb * lerp(float3(1.0, 1.0, 1.0), min(fine, 3.0), close) * lerp(0.72, 1.28, macro) * lerp(0.85, 1.15, middling);
float2 bump = lerp(BUMP(GrassN, a).xy, BUMP(GritN, a).xy, on.a) * close * 0.8;
Rough = lerp(0.95, 0.85, on.a);
Spec = 0.25;

// Rock where it's steep, in layers where there are any.
float rocky = smoothstep(0.86, 0.70, up.z + (middling - 0.5) * 0.22) * Rock.a;
if (rocky > 0.001)
{
    float2 q = (abs(up.x) > abs(up.y) ? World.yz : World.xz) * 0.01;
    float worn = ROCK(q * float2(1.0, 1.6)), worn2 = ROCK((q + float2(0.6, 0.0)) * float2(1.0, 1.6)), worn3 = ROCK((q + float2(0.0, 0.6)) * float2(1.0, 1.6));
    float layer = TEX(Noise, float2(high * 0.0065 + worn * 0.01, 0.37)).r;
    float3 stone = Rock.rgb * lerp(0.45, 1.55, worn);
    stone *= lerp(float3(1.0, 1.0, 1.0), lerp(float3(0.62, 0.5, 0.45), float3(1.45, 1.4, 1.3), smoothstep(0.35, 0.65, layer)), Layers);
    color = lerp(color, stone, rocky);
    bump = lerp(bump, float2(worn - worn2, worn - worn3) * 5.0, rocky);
}

// Snow: on the tops, and everywhere at Christmas.
float cap = smoothstep(SnowLine - 90.0, SnowLine + 90.0, high + (macro - 0.5) * 260.0);
float lying = max(Snow * smoothstep(0.55, 0.78, up.z + (middling - 0.5) * 0.25), cap * smoothstep(0.55, 0.8, up.z + (middling - 0.5) * 0.4));
// What's under it shows through: the fields don't all turn alike.
float3 cold = lerp(float3(0.47, 0.54, 0.66), white, smoothstep(0.36, 0.58, here)) * lerp(0.86, 1.04, saturate(dot(on.rgb, 2.2)));
color = lerp(color, cold, lying);
bump = lerp(bump, -lumps.yx * float2(1.0, -1.0) * 2.6 * near, lying);
Emit = float3(0.7, 0.8, 1.0) * GLINT(w) * 0.6 * GlintScale * lying;

float film = Wet * lerp(0.45, 1.0, up.z);
float pooled = Wet * smoothstep(0.99, 0.999, up.z) * smoothstep(0.62, 0.8, TEX(Noise, w * 0.09 + 0.7).r) * lerp(0.4, 1.0, on.a);
color *= lerp(1.0, 0.6, film);
Rough = lerp(lerp(Rough, lerp(0.76, 0.5, on.a), film), 0.05, pooled);
Bump = normalize(up + float3(bump * (1.0 - pooled * 0.95) + ring * pooled, 0.0));
return color;
"""

# Leaves and needles are lit through; each copy brings its own tint.
LEAF = SAMPLE + LYING % ("0.25", "0.6") + """
float3 color = Color.rgb * Color.rgb * lerp(float3(1.0, 1.0, 1.0), Tint, Alpha);
color = lerp(color * lerp(1.0, 0.7, Wet), """ + WHITE + """, lying * 0.9);
Rough = lerp(0.72, 0.45, Wet);
Spec = 0.3;
Through = lerp(color * float3(0.9, 1.0, 0.45), color * 0.4, lying);
Bump = float3(0.0, 0.0, Parameters.TwoSidedSign);  // their normals are the crown's, whichever side one sees
return color;
"""

# Blades of grass (ADHLand::Sow): they give in the wind, and further off sink
# into the ground, which looks like them from there.
GRASS_MOVES = """
float up = saturate(Pos.z / 24.0);
float gone = smoothstep(Reach * 0.55, Reach * 0.95, length(World - Eye) + Own * Reach * 0.12);
float2 way = float2(0.8, 0.6);
float gust = (0.5 + 0.5 * sin(dot(World.xy, way) * 0.0047 - Clock * 1.9 + Own)) * (0.5 + 0.5 * sin(dot(World.xy, float2(-0.35, 0.94)) * 0.0021 - Clock * 0.7));
float2 sway = way * (0.6 + 5.5 * gust) + 0.7 * sin(Clock * (4.0 + 3.0 * Own) + World.yx * 0.05);
return float3(sway * up * up, -gone * (Pos.z + 6.0) * 2.0);
"""
GRASS = SAMPLE + """
float macro = TEX(Noise, World.xy * 0.00011).r, middling = TEX(Noise, World.xy * 0.0007 + 0.3).r;
""" + DRIER + """
float3 color = Color.rgb * Color.rgb * lerp(float3(1.0, 1.0, 1.0), Tint, Alpha) * lerp(0.72, 1.18, macro);
color = lerp(color, dot(color, float3(0.3, 0.6, 0.1)) * float3(1.75, 1.35, 0.6), dry * 0.55 * Alpha) * lerp(1.0, 0.6, Wet);
Rough = lerp(0.8, 0.55, Wet);
Spec = 0.2;
Through = color * float3(0.8, 0.9, 0.4);
Bump = float3(0.0, 0.0, Parameters.TwoSidedSign);
return color;
"""

BARK = SAMPLE + LYING % ("0.5", "0.8") + """
float3 color = Color.rgb * Color.rgb * lerp(0.6, 1.4, TEX(Noise, float2(World.x + World.y, World.z * 0.25) * 0.02).r) * lerp(1.0, 0.6, Wet);
Rough = lerp(0.95, 0.6, Wet);
return lerp(color, """ + WHITE + """, lying);
"""

ROCK = SAMPLE + LYING % ("0.45", "0.7") + """
float2 q = (abs(Facing.z) > 0.6 ? World.xy : abs(Facing.x) > 0.6 ? World.yz : World.xz) * 0.01;
float grain = TEX(Noise, q * 0.31).r * 0.5 + TEX(Noise, q * 1.7 + 0.4).r * 0.5;
float3 color = Color.rgb * Color.rgb * Tint * lerp(0.55, 1.45, grain) * lerp(1.0, 0.6, Wet);
Rough = lerp(0.9, 0.4, Wet);
return lerp(color, """ + WHITE + """, lying);
"""

WATER = SAMPLE + """
#define WAVES(At) (TEX(Noise, (At) * 0.021 + float2(0.0041, 0.0023) * Clock).r * 1.6 + TEX(Noise, (At) * 0.083 - float2(0.009, 0.013) * Clock).r * 0.5 + TEX(Noise, (At) * 0.31 + float2(0.031, -0.022) * Clock).r * 0.14)
float2 w = World.xy * 0.01;
float still = Snow * Freezes;
float wave = WAVES(w);
float2 slope = float2(wave - WAVES(w + float2(0.4, 0.0)), wave - WAVES(w + float2(0.0, 0.4)));
// Further away they're smaller than a pixel, and only spread what's mirrored.
float close = smoothstep(90000.0, 3000.0, Depth);
Bump = normalize(float3(slope * lerp(0.5, 1.6, close) * (1.0 - still), 1.0));
Rough = lerp(lerp(0.2, 0.06, close), 0.42, still);
Spec = lerp(0.5, 0.35, still);
float3 ice = lerp(float3(0.36, 0.45, 0.54), float3(0.62, 0.67, 0.74), smoothstep(0.4, 0.6, TEX(Noise, w * 0.017).r));
return lerp(float3(0.008, 0.021, 0.025), ice, still);
"""

# Walls and roofs: every copy of a cube, a tube or a gable brings its colour,
# what it's made of (ADHLand's EStuff), its size and how many windows are lit.
BUILT = SAMPLE + LYING % ("0.35", "0.6") + """
float3 p = Local * 0.01 * Size;
float3 q = abs(Local * 0.01);
bool round_ = Kind > 9.5;
int kind = int(Kind + 0.5) - (round_ ? 10 : 0);
bool roof = Facing.z > 0.25;
float3 side = normalize(cross(float3(0.0, 0.0, 1.0), Facing) + float3(0.00001, 0.0, 0.0));
bool ends = q.x * 1.0 >= q.y;
float wide = ends ? Size.y : Size.x;
float u = round_ ? atan2(p.y, p.x) * Size.x * 0.5 : roof ? p.y : ends ? p.y : p.x;
float h = p.z + Size.z * 0.5;
float px = max(Depth * 0.01 * 0.0011, 0.0005);
float near = smoothstep(9000.0, 2500.0, Depth);
float grime = TEX(Noise, float2(u + Seed * 40.0, h * 0.4) * 0.05).r, spots = TEX(Noise, float2(u, h + Seed * 90.0) * 0.31).r;
float3 color = Tint * lerp(0.72, 1.18, grime) * lerp(0.92, 1.06, spots);
float3 n = Facing;
Rough = 0.85;
Metal = 0.0;
Emit = float3(0.0, 0.0, 0.0);
if (kind <= 3 && !roof && Facing.z > -0.25)
{
    // Windows: as many as go into the wall, floor by floor.
    float4 open = kind == 0 ? float4(0.27, 0.73, 0.3, 0.78) : kind == 1 ? float4(0.03, 0.97, 0.36, 0.84) : kind == 2 ? float4(0.03, 0.97, 0.05, 0.95) : float4(0.04, 0.96, 0.62, 0.86);
    float step_ = kind == 0 ? 2.6 : kind == 3 ? 6.0 : 3.4, tall = kind == 3 ? 6.6 : 3.3;
    float many = max(floor(wide / step_), 1.0);
    float2 cell = float2((u / wide + 0.5) * many, h / tall);
    float2 in_ = frac(cell);
    float2 soft = px / float2(wide / many, tall);
    float2 lo = saturate((in_ - open.xz) / soft + 0.5), hi = saturate((open.yw - in_) / soft + 0.5);
    float2 share = open.yw - open.xz;
    float2 seen = lerp(lo * hi, share, saturate(soft * 1.5 - 0.5));
    float pane = seen.x * seen.y * (h > Size.z - 1.0 ? 0.0 : 1.0);
    float2 own = floor(cell) + float2(ends ? 31.0 : 0.0, sign(ends ? Facing.x : Facing.y) * 17.0) + Seed * 977.0;
    float roll = frac(sin(dot(own, float2(127.1, 311.7))) * 43758.5453), other = frac(roll * 57.31);
    color = kind == 0 ? color * lerp(0.86, 1.1, frac(sin(dot(floor(float2(u * 4.0 + 0.5 * fmod(floor(h * 13.0), 2.0), h * 13.0)), float2(12.99, 78.23))) * 43758.5) * near + 0.5 * (1.0 - near)) : color;
    float3 dark = lerp(float3(0.012, 0.016, 0.02), float3(0.06, 0.055, 0.05), other * 0.6);
    color = lerp(color, dark, pane);
    Rough = lerp(Rough, 0.08, pane);
    float lit = lerp(step(roll, Lit), Lit, saturate(max(soft.x, soft.y) * 2.0 - 0.6));
    Emit = lerp(float3(1.0, 0.62, 0.3), float3(0.8, 0.9, 1.0), kind == 2 ? 0.7 * other : 0.25 * other) * pane * lit * lerp(0.35, 1.2, other) * Shine;
}
if (kind == 3 || kind == 4)
{
    // Corrugated, with rust where the water runs.
    float rib = u * 6.2831853 / (kind == 4 ? 0.28 : 0.45);
    n = normalize(n + side * cos(rib) * 0.45 * near);
    color *= lerp(1.0, lerp(0.72, 1.12, sin(rib) * 0.5 + 0.5), near);
    float rust = smoothstep(0.52, 0.72, TEX(Noise, float2(u * 0.35 + Seed * 7.0, h * 0.06)).r * 0.6 + spots * 0.4) * saturate(1.3 - Seed);
    color = lerp(color, float3(0.16, 0.055, 0.022) * lerp(0.6, 1.4, spots), rust * 0.75 * (Emit.r > 0.0 ? 0.0 : 1.0));
    Rough = lerp(min(Rough, 0.5), 0.95, rust);
    Metal = 0.0;
}
if (kind == 5)
{
    float board = u / 0.24;
    float edge = saturate((abs(frac(board) - 0.5) - 0.44) / 0.06) * near;
    color *= lerp(0.8, 1.12, frac(sin(floor(board) * 91.7 + Seed) * 43758.5)) * (1.0 - 0.65 * edge);
}
if (kind == 6)
{
    float log_ = h / 0.27;
    float curve = frac(log_) - 0.5;
    color *= lerp(0.8, 1.15, frac(sin(floor(log_) * 57.3 + Seed) * 43758.5)) * lerp(1.0, 1.0 - 0.75 * smoothstep(0.36, 0.5, abs(curve)), near);
    n = normalize(n + float3(0.0, 0.0, 1.0) * curve * 1.6 * near);
}
if (kind == 7)
{
    float row = h / (0.2 * max(sqrt(1.0 - Facing.z * Facing.z), 0.3));
    float slate = frac(sin(dot(floor(float2(u * 4.0 + 0.5 * fmod(floor(row), 2.0), row)), float2(12.99, 78.23))) * 43758.5);
    color *= lerp(1.0, lerp(0.7, 1.2, slate) * lerp(0.6, 1.0, smoothstep(0.0, 0.25, frac(row))), near);
}
color *= lerp(1.0, 0.68, Wet);
Rough *= lerp(1.0, 0.55, Wet);
color = lerp(color, """ + WHITE + """, lying);
Rough = lerp(Rough, 0.92, lying);
Emit *= 1.0 - lying;
Bump = n;
return color;
"""


def landscape(noise, sets=None):
    """The ground, what grows on it and what stands there."""
    if sets is None:
        sets = {name: [unreal.load_asset("/Game/Art/Textures/T_%s_%s" % (name, kind)) for kind in "CNR"] for name in ("grass004", "gravel043")}
    number, vector, each = unreal.MaterialExpressionScalarParameter, unreal.MaterialExpressionVectorParameter, unreal.MaterialExpressionPerInstanceCustomData
    three = unreal.MaterialExpressionPerInstanceCustomData3Vector

    def begin(name, shading=None, depth=False, **settings):
        graph = Graph(name, shading, **settings)
        graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition))
        graph.feed("Facing", graph.node(unreal.MaterialExpressionVertexNormalWS))
        graph.feed("Snow", graph.node(number, parameter_name="Snow", default_value=0.0))
        graph.wet()
        if depth:
            graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
        graph.textures(Noise=noise)
        return graph

    graph = begin("M_Land", depth=True, tangent_space_normal=False)
    graph.feed("GlintScale", graph.node(number, parameter_name="GlintScale", default_value=1.0))
    graph.feed("SnowLine", graph.node(number, parameter_name="SnowLine", default_value=9000.0))
    graph.feed("Layers", graph.node(number, parameter_name="Layers", default_value=0.0))
    # How far the two maps go, m, and whether the mesh knows better how it slopes.
    graph.feed("Reach", graph.node(vector, parameter_name="Reach", default_value=unreal.LinearColor(640.0, 5120.0, 0.0, 0.0)))
    rock = graph.node(vector, parameter_name="Rock", default_value=unreal.LinearColor(0.16, 0.15, 0.14, 1.0))
    whole = graph.node(unreal.MaterialExpressionAppendVector)
    mel.connect_material_expressions(rock, "", whole, "A")
    mel.connect_material_expressions(rock, "A", whole, "B")
    graph.feed("Rock", whole)
    graph.textures(GrassC=sets["grass004"][0], GrassN=sets["grass004"][1], GritC=sets["gravel043"][0], GritN=sets["gravel043"][1], NearC=sets["grass004"][0], FarC=sets["grass004"][0])
    graph.feed("Slope", graph.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="Slope", texture=noise, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS))
    graph.finish(LAND, dict(SURFACE, Emit=(F3, P.MP_EMISSIVE_COLOR)))

    def grown(name, code, outputs, shading=None, **settings):
        graph = begin(name, shading, **settings)
        graph.feed("Color", graph.node(unreal.MaterialExpressionVertexColor))
        graph.feed("Alpha", graph.node(unreal.MaterialExpressionVertexColor), "A")
        graph.feed("Tint", graph.node(three, data_index=0, const_default_value=unreal.LinearColor(1.0, 1.0, 1.0, 1.0)))
        return graph.finish(code, outputs)

    rough = {"Rough": (F1, P.MP_ROUGHNESS)}
    slots = {
        "Leaf": grown("M_Leaf", LEAF, dict(SURFACE, Through=(F3, P.MP_SUBSURFACE_COLOR)), unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE, two_sided=True),
        "Bark": grown("M_Bark", BARK, rough),
        "Rock": grown("M_Rock", ROCK, rough),
    }

    graph = Graph("M_Grass", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE, two_sided=True)
    graph.feed("Pos", graph.node(unreal.MaterialExpressionPreSkinnedPosition))
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition, world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS))
    graph.feed("Eye", graph.node(unreal.MaterialExpressionCameraPositionWS))
    graph.feed("Clock", graph.node(unreal.MaterialExpressionTime))
    graph.feed("Reach", graph.node(number, parameter_name="Reach", default_value=4200.0))
    graph.feed("Own", graph.node(each, data_index=3))
    graph.block(GRASS_MOVES, {}, P.MP_WORLD_POSITION_OFFSET)
    graph.inputs = []
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition))
    graph.feed("Color", graph.node(unreal.MaterialExpressionVertexColor))
    graph.feed("Alpha", graph.node(unreal.MaterialExpressionVertexColor), "A")
    graph.feed("Tint", graph.node(three, data_index=0, const_default_value=unreal.LinearColor(1.0, 1.0, 1.0, 1.0)))
    graph.wet()
    graph.textures(Noise=noise)
    slots["Grass"] = graph.finish(GRASS, dict(SURFACE, Through=(F3, P.MP_SUBSURFACE_COLOR)))

    graph = begin("M_Water", depth=True)
    graph.feed("Clock", graph.node(unreal.MaterialExpressionTime))
    graph.feed("Freezes", graph.node(number, parameter_name="Freezes", default_value=0.0))
    graph.finish(WATER, SURFACE)

    graph = begin("M_Built", depth=True, tangent_space_normal=False)
    graph.feed("Local", graph.node(unreal.MaterialExpressionLocalPosition))
    graph.feed("Tint", graph.node(three, data_index=0))
    graph.feed("Kind", graph.node(each, data_index=3))
    graph.feed("Seed", graph.node(each, data_index=4))
    graph.feed("Lit", graph.node(each, data_index=5))
    graph.feed("Size", graph.node(three, data_index=6))
    graph.feed("Shine", graph.node(number, parameter_name="Shine", default_value=1.0))
    slots["Wall"] = graph.finish(BUILT, dict(SURFACE, Metal=(F1, P.MP_METALLIC), Emit=(F3, P.MP_EMISSIVE_COLOR)))

    there = os.path.join(UNREAL, "Art", "land")
    for name in sorted(f[:-4] for f in os.listdir(there) if f.endswith(".glb")):
        import_file(os.path.join(there, name + ".glb"), "/Game/Art/Incoming/" + name)
        found = [a for a in assets.list_assets("/Game/Art/Incoming/" + name, recursive=True) if isinstance(unreal.load_asset(a), unreal.StaticMesh)]
        if len(found) != 1:
            problems.append("%s: %d meshes in the file" % (name, len(found)))
            continue
        target = "/Game/Art/Land/" + name
        if assets.does_asset_exist(target):
            assets.delete_asset(target)
        assets.rename_asset(found[0].split(".")[0], target)
        mesh = unreal.load_asset(target)
        leafy = False
        for index, slot in enumerate(mesh.get_editor_property("static_materials")):
            kind = str(slot.get_editor_property("material_slot_name"))
            leafy = leafy or kind in ("Leaf", "Grass")
            mesh.set_material(index, slots[kind])
        nanite = mesh.get_editor_property("nanite_settings")
        plain = name == "Gable" or name.endswith("Far")
        nanite.set_editor_property("enabled", not plain)
        if not plain:
            if leafy:
                # Or a wood would thin out with the distance.
                nanite.set_editor_property("shape_preservation", unreal.NaniteShapePreservation.PRESERVE_AREA)
            nanite.set_editor_property("fallback_target", unreal.NaniteFallbackTarget.PERCENT_TRIANGLES)
            nanite.set_editor_property("fallback_percent_triangles", 1.0 if name.startswith("Corn") else 0.3 if name.startswith("Turf") else 0.12)
            nanite.set_editor_property("fallback_relative_error", 0.0)
        mesh.set_editor_property("nanite_settings", nanite)
        box = mesh.get_bounding_box()
        unreal.log("DHART %s size %s .. %s, triangles %d" % (target, box.min, box.max, mesh.get_num_triangles(0)))
        assets.save_loaded_asset(mesh)
    assets.delete_directory("/Game/Art/Incoming")


# What arcade races are about (build_items.py). The colour's alpha: 0 paint, 0.5 bare metal, 1 it glows.
ITEM = SAMPLE + """
float grime = TEX(Noise, (Local.xy + Local.z * 0.7) * 0.013).r;
float metal = saturate(1.0 - abs(Alpha - 0.5) * 4.0);
float glows = saturate(Alpha * 4.0 - 3.0);
Rough = lerp(lerp(0.42, 0.3, metal) + (grime - 0.5) * 0.35, 0.6, glows) * lerp(1.0, 0.6, Wet);
Metal = metal;
float3 color = Color.rgb * Color.rgb;
Emit = color * glows * 14.0;
return color * lerp(0.7, 1.1, grime) * lerp(1.0, 1.35, metal) * (1.0 - glows * 0.7);
"""
CRATE = SAMPLE + """
float3 orh = TEX(BaseR, UV).rgb;
Bump = BUMP(BaseN, UV);
Rough = lerp(0.6, 1.0, orh.g) * lerp(1.0, 0.6, Wet);
Spec = 0.4;
return TEX(BaseC, UV).rgb * Color.rgb * Color.rgb * 1.25 * orh.r * lerp(1.0, 0.6, Wet);
"""
# Oil in the light goes through all colours, as thick as it is.
SLICK = SAMPLE + """
float2 q = World.xy * 0.01;
float thick = TEX(Noise, q * 0.07).r + TEX(Noise, q * 0.19 + 0.3).r * 0.2;
float3 film = 0.5 + 0.5 * cos(6.2832 * (thick * 2.2 + float3(0.0, 0.33, 0.67)));
Rough = 0.07;
Spec = 0.7;
Metal = 0.35;
film = lerp(dot(film, 0.333).xxx, film, 0.55);
return 0.004 + film * film * 0.022;
"""
# Fire, seen through from any side: brightest where there's most of it on the way.
FLAME = SAMPLE + """
float deep = pow(saturate(abs(dot(normalize(Eye), normalize(Facing)))), 1.6);
float2 at = float2(UV.x * 0.35, UV.y * 0.22 - Clock * 0.9);
float lick = TEX(Noise, at + Seed).r * TEX(Noise, at * 2.3 + Seed * 1.7 - Clock * 0.4).r;
float along = lerp(1.0, saturate(1.15 - UV.y) * saturate(UV.y * 12.0 + 0.5), Tail);
return Color * Strength * deep * along * smoothstep(0.05, 0.4, lick);
"""


def arcade(noise):
    each, three = unreal.MaterialExpressionPerInstanceCustomData, unreal.MaterialExpressionPerInstanceCustomData3Vector
    glows = {"Rough": (F1, P.MP_ROUGHNESS), "Metal": (F1, P.MP_METALLIC), "Emit": (F3, P.MP_EMISSIVE_COLOR)}

    item = Graph("M_Item")
    item.feed("Color", item.node(unreal.MaterialExpressionVertexColor))
    item.feed("Alpha", item.node(unreal.MaterialExpressionVertexColor), "A")
    item.feed("Local", item.node(unreal.MaterialExpressionLocalPosition))
    item.wet()
    item.textures(Noise=noise)

    wood = Graph("M_CrateWood")
    wood.feed("UV", wood.node(unreal.MaterialExpressionTextureCoordinate))
    wood.feed("Color", wood.node(unreal.MaterialExpressionVertexColor))
    wood.wet()
    planks = [unreal.load_asset("/Game/Art/Textures/T_planks023a_" + kind) for kind in "CNR"]
    wood.textures(BaseC=planks[0], BaseN=planks[1], BaseR=planks[2])

    slick = Graph("M_Slick")
    slick.feed("World", slick.node(unreal.MaterialExpressionWorldPosition))
    slick.textures(Noise=noise)

    flame = Graph("M_Flame", unreal.MaterialShadingModel.MSM_UNLIT, blend_mode=unreal.BlendMode.BLEND_ADDITIVE, two_sided=True)
    flame.feed("UV", flame.node(unreal.MaterialExpressionTextureCoordinate))
    flame.feed("Eye", flame.node(unreal.MaterialExpressionCameraVectorWS))
    flame.feed("Facing", flame.node(unreal.MaterialExpressionVertexNormalWS))
    flame.feed("Clock", flame.node(unreal.MaterialExpressionTime))
    flame.feed("Color", flame.node(three, data_index=0))
    flame.feed("Strength", flame.node(each, data_index=3))
    flame.feed("Seed", flame.node(each, data_index=4))
    flame.feed("Tail", flame.node(each, data_index=5))
    flame.textures(Noise=noise)

    slots = {
        "Item": item.finish(ITEM, glows),
        "Wood": wood.finish(CRATE, SURFACE),
        "Slick": slick.finish(SLICK, {"Rough": (F1, P.MP_ROUGHNESS), "Spec": (F1, P.MP_SPECULAR), "Metal": (F1, P.MP_METALLIC)}),
        "Flame": flame.finish(FLAME, {}),
    }

    there = os.path.join(UNREAL, "Art", "arcade")
    for name in ("items", "mud_splat"):
        picture = texture(os.path.join(there, name + ".png"), "T_" + name, "color")
        picture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
        picture.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        picture.set_editor_property("never_stream", True)
        assets.save_loaded_asset(picture)
    for name in sorted(f[:-4] for f in os.listdir(there) if f.endswith(".glb")):
        import_file(os.path.join(there, name + ".glb"), "/Game/Art/Incoming/" + name)
        found = [a for a in assets.list_assets("/Game/Art/Incoming/" + name, recursive=True) if isinstance(unreal.load_asset(a), unreal.StaticMesh)]
        if len(found) != 1:
            problems.append("%s: %d meshes in the file" % (name, len(found)))
            continue
        target = "/Game/Art/Arcade/" + name
        if assets.does_asset_exist(target):
            assets.delete_asset(target)
        assets.rename_asset(found[0].split(".")[0], target)
        mesh = unreal.load_asset(target)
        kinds = [str(slot.get_editor_property("material_slot_name")) for slot in mesh.get_editor_property("static_materials")]
        for index, kind in enumerate(kinds):
            mesh.set_material(index, slots[kind])
        nanite = mesh.get_editor_property("nanite_settings")
        nanite.set_editor_property("enabled", "Flame" not in kinds)
        nanite.set_editor_property("fallback_target", unreal.NaniteFallbackTarget.PERCENT_TRIANGLES)
        nanite.set_editor_property("fallback_percent_triangles", 0.3)
        nanite.set_editor_property("fallback_relative_error", 0.0)
        mesh.set_editor_property("nanite_settings", nanite)
        box = mesh.get_bounding_box()
        unreal.log("DHART %s size %s .. %s, triangles %d" % (target, box.min, box.max, mesh.get_num_triangles(0)))
        assets.save_loaded_asset(mesh)
    assets.delete_directory("/Game/Art/Incoming")


def copy_sounds():
    """The game reads the recordings itself (DHSound.cpp)."""
    there = os.path.join(UNREAL, "Content", "Audio")
    os.makedirs(there, exist_ok=True)
    for name in sorted(os.listdir(SOUNDS)):
        if name.endswith((".wav", ".ogg")):
            shutil.copyfile(os.path.join(SOUNDS, name), os.path.join(there, name))


def main():
    if "-onlypeople" in unreal.SystemLibrary.get_command_line():
        noise = unreal.load_asset("/Game/Art/Textures/T_Noise")
        wisp(noise)
        people(noise)
    elif "-onlycrowd" in unreal.SystemLibrary.get_command_line():
        crowd()
    elif "-onlyland" in unreal.SystemLibrary.get_command_line():
        sky()
        landscape(unreal.load_asset("/Game/Art/Textures/T_Noise"))
    elif "-onlycars" in unreal.SystemLibrary.get_command_line():
        cars(unreal.load_asset("/Game/Art/Textures/T_Noise"))
    elif "-onlytracks" in unreal.SystemLibrary.get_command_line():
        sets = {name: [unreal.load_asset("/Game/Art/Textures/T_%s_%s" % (name, kind)) for kind in "CNR"] for name in SETS}
        tracks(unreal.load_asset("/Game/Art/Textures/T_Noise"), sets)
    elif "-onlyarcade" in unreal.SystemLibrary.get_command_line():
        arcade(unreal.load_asset("/Game/Art/Textures/T_Noise"))
    else:
        everything()
    for problem in problems:
        unreal.log_error("DHART " + problem)
    unreal.log("DHART finished with %d problems" % len(problems))


def tracks(noise, sets):
    """What the cars drive on."""
    dirt = Graph("M_Dirt")
    dirt.feed("UV", dirt.node(unreal.MaterialExpressionTextureCoordinate))
    dirt.feed("Groove", dirt.node(unreal.MaterialExpressionTextureCoordinate, coordinate_index=1))
    dirt.feed("Size", dirt.node(unreal.MaterialExpressionVectorParameter, parameter_name="Size", default_value=unreal.LinearColor(18.0, 401.06, 0.0, 0.0)))
    dirt.feed("World", dirt.node(unreal.MaterialExpressionWorldPosition))
    dirt.feed("Depth", dirt.node(unreal.MaterialExpressionPixelDepth))
    dirt.wet()
    dirt.fine()
    # Nought at night, when there's none.
    dirt.feed("Sun", dirt.node(unreal.MaterialExpressionSkyAtmosphereLightDirection, light_index=0))
    packed, loose = sets["muddytracks"], sets["ground112"]
    dirt.textures(PackedC=packed[0], PackedN=packed[1], PackedR=packed[2], LooseC=loose[0], LooseN=loose[1], LooseR=loose[2], Noise=noise, Damp=noise, Marks=noise, Ruts=noise)
    dirt.finish(DIRT, SURFACE)
    track("M_Asphalt", sets["asphalt031"], noise, ASPHALT, Damp=noise, Marks=noise)
    track("M_Snow", None, noise, SNOW_TRACK, dict(SURFACE, Emit=(F3, P.MP_EMISSIVE_COLOR)), Damp=noise, Marks=noise, Ruts=noise)


def everything():
    noise = texture(os.path.join(UNREAL, "Art", "macro_noise.png"), "T_Noise", "data")
    sets = {}
    for name in SETS:
        folder = os.path.join(TEXTURES, name)
        sets[name] = [
            texture(os.path.join(folder, "albedo.jpg"), "T_%s_C" % name, "color"),
            texture(os.path.join(folder, "normal.jpg"), "T_%s_N" % name, "normal"),
            texture(os.path.join(folder, "orh.jpg"), "T_%s_R" % name, "data"),
        ]

    tracks(noise, sets)

    world = "World.xy * 0.01"
    barrier(sets["concrete034"], noise)
    roof(noise)
    ground("M_Fairground", sets["gravel043"], noise, world, "2.2", "float3(0.72, 0.69, 0.66)", "lerp(0.6, 1.0, orh.g)")
    infield(sets, noise)
    ground("M_Stand", sets["concrete034"], noise, BOXED, "2.4", "float3(0.7, 0.69, 0.66)")
    ground("M_Planks", sets["planks023a"], noise, BOXED, "2.0", "float3(0.8, 0.76, 0.7)")
    props(noise)
    fence()
    sky()
    snowy = dict(SURFACE, Emit=(F3, P.MP_EMISSIVE_COLOR))
    track("M_SnowGround", None, noise, SNOW_GROUND, snowy)
    puff(noise)
    snowfall()
    beam()
    wisp(noise)
    people(noise)
    crowd()
    landscape(noise, sets)
    arcade(noise)
    cars(noise)
    copy_sounds()


def cars(noise):
    color = unreal.LinearColor
    for name in ("wear", "bumps"):
        texture(os.path.join(UNREAL, "Art", "wear", name + ".png"), "T_" + name.capitalize(), "four")
    slots = dict(car_slots(noise), **trailer_slots(noise), **{
        "Paint": car_part("M_CarPaint", noise, color(0.42, 0.045, 0.03), "0.38", "0.25", "1.0", coat=True),
        "Primer": car_part("M_CarPrimer", noise, color(0.9, 0.9, 0.9), "0.75", "0.0", "1.0"),
        "Rust": car_part("M_CarRust", noise, color(0.2, 0.075, 0.03), "0.9", "0.0", "0.6"),
        "Chrome": car_part("M_CarChrome", noise, color(0.9, 0.9, 0.9), "0.16", "1.0", "0.5", scars=0.0),
        "Trim": car_part("M_CarTrim", noise, color(1.0, 1.0, 1.0), "0.7", "0.0", "0.5", scars=0.3),
        "Tyre": car_part("M_CarTyre", noise, color(0.02, 0.019, 0.018), "0.9", "0.0", "0.5", base="Tint", scars=0.0),
        "Rim": car_part("M_CarRim", noise, color(0.35, 0.35, 0.36), "0.45", "0.6", "0.6", base="Tint"),
        "Lamps": lamps(noise),
        "Glass": car_glass(noise),
    })
    import_clod()
    import_cars(slots)


main()
