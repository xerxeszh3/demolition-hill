# SPDX-License-Identifier: GPL-3.0-or-later
"""Fills Content/Art from unreal/Art and the Godot game's textures.

Run it once after building, and again when the art changes (from the repository's root):

    UnrealEditor-Cmd.exe <full path>/unreal/DemolitionHill.uproject -run=pythonscript
        -script=<full path>/unreal/Scripts/import_art.py -unattended -nosplash -AllowCommandletRendering

Nothing it makes is kept in git.
"""
import os

import unreal

UNREAL = os.path.abspath(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
TEXTURES = os.path.join(UNREAL, "..", "game", "assets", "textures")
CARS = ["Sedan", "Coupe", "Wagon", "Hatch", "Van", "Muscle", "Wheel"]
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
    assets.save_loaded_asset(asset)
    return asset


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

    def textures(self, **named):
        for name, asset in named.items():
            sampler = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
            if name.endswith("N"):
                sampler = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
            elif name.endswith("R") or name in ("Noise", "Damp"):
                sampler = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS
            self.feed(name, self.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name=name, texture=asset, sampler_type=sampler))

    def finish(self, code, outputs):
        """outputs: name -> (type, material property). BaseColor comes back from the code itself."""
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
        # What isn't lit only glows.
        unlit = self.material.get_editor_property("shading_model") == unreal.MaterialShadingModel.MSM_UNLIT
        if not mel.connect_material_property(custom, "return" if outputs else "", P.MP_EMISSIVE_COLOR if unlit else P.MP_BASE_COLOR):
            problems.append(self.name + ": base colour not connected")
        for name, (_, prop) in outputs.items():
            if not mel.connect_material_property(custom, name, prop):
                problems.append("%s: output %s not connected" % (self.name, name))
        for error in mel.recompile_material(self.material) or []:
            problems.append("%s: %s" % (self.name, error))
        assets.save_loaded_asset(self.material)
        return self.material


F1 = unreal.CustomMaterialOutputType.CMOT_FLOAT1
F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT3
P = unreal.MaterialProperty
SURFACE = {"Rough": (F1, P.MP_ROUGHNESS), "Spec": (F1, P.MP_SPECULAR), "Bump": (F3, P.MP_NORMAL)}

SAMPLE = """
#define TEX(T, At) Texture2DSample(T, T##Sampler, At)
#define BUMP(T, At) UnpackNormalMap(Texture2DSample(T, T##Sampler, At))
"""

# The groove, cushion and damp patches of game/shaders/track_dirt.gdshader.
DIRT = SAMPLE + """
float across = UV.x, along = UV.y;
float2 w = World.xy * 0.01;
float macro = TEX(Noise, w * 0.011).r;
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

float u = across / 18.0;
float cushion = smoothstep(0.82, 0.98, u) + (1.0 - smoothstep(0.0, 0.06, u)) * 0.6;
float off = abs(u - 0.38) / 0.32 + (macro - 0.5) * 0.7;
float groove = saturate(1.0 - smoothstep(0.55, 1.05, off)) * (1.0 - cushion);
// The higher grain wins where the two meet.
float mixed = saturate((groove - 0.5) * 2.2 + 0.5 + (packedR.b - looseR.b) * 0.7);
mixed = lerp(mixed, groove, abs(groove - 0.5) * 2.0);

float wander = (TEX(Noise, float2(along * 0.004, 0.37)).r - 0.5) * 3.0;
float deep = TEX(Noise, float2((across + wander) * 0.21, along * 0.0025)).r;
float deep2 = TEX(Noise, float2((across + 0.06 + wander) * 0.21, along * 0.0025)).r;
float rut = smoothstep(0.3, 0.7, deep);
float slope = (smoothstep(0.3, 0.7, deep2) - rut) / 0.06 * (1.0 - cushion);

float wet = TEX(Damp, float2(u, along / 401.06)).r;
wet = saturate(wet + (0.5 - rut) * 0.35 * step(0.02, wet));
float damp = saturate(groove * 0.62 * lerp(0.6, 1.0, macro) + wet * 0.55);
float3 color = lerp(loose * float3(0.8, 0.68, 0.58), packed, mixed) * lerp(0.85, 1.12, macro);
float height = lerp(looseR.b, packedR.b, mixed);
color *= lerp(1.0, 0.52, damp) * lerp(0.76, 1.12, rut);
float rough = lerp(lerp(looseR.g, packedR.g, mixed), 0.42, damp * 0.75);
float level = wet * 0.62 - (rut - 0.5) * 0.5;
float pooled = wet * smoothstep(level + 0.06, level - 0.1, height);
color *= lerp(1.0, 0.55, pooled);
Rough = lerp(rough, 0.07, pooled);
Spec = lerp(0.3, 0.5, max(damp * 0.6, pooled));
float3 n = lerp(looseN, packedN, mixed);
n.xy = n.xy * 1.3 - float2(slope * 0.12, 0.0);
n.xy *= 1.0 - pooled * 0.94;
Bump = normalize(n);

// Chalk squares across the start line.
float from = along > 200.0 ? along - 401.06 : along;
if (abs(from) < 1.0)
{
    float2 cell = floor(float2(across, from + 1.0));
    float white = fmod(cell.x + cell.y, 2.0);
    float kept = smoothstep(0.42, 0.68, detail * 0.55 + height * 0.6);
    color = lerp(color, lerp(float3(0.07, 0.06, 0.055), float3(0.78, 0.76, 0.7), white), kept * 0.9);
    Rough = lerp(Rough, 0.95, kept);
}
return color;
"""

# One texture set laid at two sizes so it doesn't repeat, tinted by big patches.
PLAIN = SAMPLE + """
float2 w = %(uv)s;
float macro = TEX(Noise, World.xy * 0.00011).r;
float turn = smoothstep(0.4, 0.6, TEX(Noise, World.xy * 0.0007 + 0.3).r);
float2 a = w / %(tile)s, b = w.yx / %(tile)s * 0.73 + 0.31;
float3 color = lerp(TEX(BaseC, a).rgb, TEX(BaseC, b).rgb, turn);
float3 orh = lerp(TEX(BaseR, a).rgb, TEX(BaseR, b).rgb, turn);
Bump = normalize(lerp(BUMP(BaseN, a), BUMP(BaseN, b), turn));
Rough = %(rough)s;
Spec = 0.35;
return color * %(tint)s * lerp(0.75, 1.15, macro);
"""

PAINT = SAMPLE + """
float3 p = Local * 0.01;
float grime = TEX(Noise, p.xz * 0.9 + p.y * 0.7).r;
float fine = TEX(Noise, (p.xy + p.z) * 5.0).r;
float low = smoothstep(0.15, -0.35, p.z + (grime - 0.5) * 0.5);
float mud = saturate(low * smoothstep(0.35, 0.6, grime * 0.6 + fine * 0.4) * 1.3 + low * 0.25);
float dust = saturate(0.1 + low * 0.35 + (fine - 0.5) * 0.2);
float3 color = %(base)s;
color = lerp(color, float3(0.26, 0.19, 0.13), dust * %(dust)s);
color = lerp(color, float3(0.10, 0.065, 0.04), mud);
Rough = lerp(lerp(%(rough)s, 0.75, dust * %(dust)s), 0.9, mud);
Metal = %(metal)s * (1.0 - max(mud, dust * 0.5));
%(coat)s
return color;
"""


# The nearest of the three flat ways to lay a picture on a box.
BOXED = "(abs(Facing.z) > 0.6 ? World.xy : (abs(Facing.x) > 0.6 ? World.yz : World.xz)) * 0.01"

# Every copy brings its own colour, roughness, metal and glow (ADHFair::FBatch).
PROPS = SAMPLE + """
float grime = TEX(Noise, (World.xy + World.z * 0.7) * 0.0031).r;
Rough = saturate(RoughIn + (grime - 0.5) * 0.25);
Metal = MetalIn;
Emit = Color * Glow;
return Color * lerp(0.75, 1.1, grime) * (Glow > 0.2 ? 0.3 : 1.0);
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

# The Godot game's night sky, turned the same way (see ADHGameMode::LightNight).
SKY = {
    "cube": """
float3 d = -Parameters.CameraVector;
return min(TextureCubeSampleLevel(Sky, SkySampler, float3(-d.y, d.x, d.z), 0).rgb, 60.0) * Energy;
""",
    "flat": """
float3 d = -Parameters.CameraVector;
float2 at = float2(frac(atan2(d.y, d.x) / 6.2831853), acos(clamp(d.z, -1.0, 1.0)) / 3.1415927);
return min(Texture2DSampleLevel(Sky, SkySampler, at, 0).rgb, 60.0) * Energy;
""",
}


def ground(name, base, noise, uv, tile, tint, rough="orh.g"):
    graph = Graph(name)
    if "Facing" in uv:
        graph.feed("Facing", graph.node(unreal.MaterialExpressionVertexNormalWS))
    graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition))
    graph.textures(BaseC=base[0], BaseN=base[1], BaseR=base[2], Noise=noise)
    graph.finish(PLAIN % {"uv": uv, "tile": tile, "tint": tint, "rough": rough}, SURFACE)


def car_part(name, noise, tint, rough, metal, dust, coat=False, base="Color.rgb * Tint"):
    graph = Graph(name, unreal.MaterialShadingModel.MSM_CLEAR_COAT if coat else None)
    graph.feed("Local", graph.node(unreal.MaterialExpressionLocalPosition))
    graph.feed("Color", graph.node(unreal.MaterialExpressionVertexColor))
    graph.feed("Tint", graph.node(unreal.MaterialExpressionVectorParameter, parameter_name="Tint", default_value=tint))
    graph.textures(Noise=noise)
    outputs = {"Rough": (F1, P.MP_ROUGHNESS), "Metal": (F1, P.MP_METALLIC)}
    if coat:
        outputs["Coat"] = (F1, P.MP_CUSTOM_DATA0)
        outputs["CoatRough"] = (F1, P.MP_CUSTOM_DATA1)
    return graph.finish(PAINT % {
        "rough": rough, "metal": metal, "dust": dust, "base": base,
        "coat": "Coat = 1.0 - max(mud, dust); CoatRough = 0.08 + dust * 0.4;" if coat else "",
    }, outputs)


def lamps(noise):
    graph = Graph("M_CarLamps")
    graph.feed("Color", graph.node(unreal.MaterialExpressionVertexColor))
    graph.feed("Glow", graph.node(unreal.MaterialExpressionVertexColor), "A")
    return graph.finish("Rough = 0.1; Emit = Color.rgb * Glow * 6.0; return Color.rgb * 0.35;",
                        {"Rough": (F1, P.MP_ROUGHNESS), "Emit": (F3, P.MP_EMISSIVE_COLOR)})


def props(noise):
    graph = Graph("M_Props")
    each = unreal.MaterialExpressionPerInstanceCustomData
    graph.feed("World", graph.node(unreal.MaterialExpressionWorldPosition))
    graph.feed("Color", graph.node(unreal.MaterialExpressionPerInstanceCustomData3Vector, data_index=0))
    graph.feed("RoughIn", graph.node(each, data_index=3))
    graph.feed("MetalIn", graph.node(each, data_index=4))
    graph.feed("Glow", graph.node(each, data_index=5))
    graph.textures(Noise=noise)
    graph.finish(PROPS, {"Rough": (F1, P.MP_ROUGHNESS), "Metal": (F1, P.MP_METALLIC), "Emit": (F3, P.MP_EMISSIVE_COLOR)})


def fence():
    graph = Graph("M_Fence", blend_mode=unreal.BlendMode.BLEND_MASKED, two_sided=True)
    graph.feed("UV", graph.node(unreal.MaterialExpressionTextureCoordinate))
    graph.feed("Depth", graph.node(unreal.MaterialExpressionPixelDepth))
    graph.finish(FENCE, {"Rough": (F1, P.MP_ROUGHNESS), "Metal": (F1, P.MP_METALLIC), "Mask": (F1, P.MP_OPACITY_MASK)})


def sky():
    import_file(os.path.join(UNREAL, "..", "game", "assets", "sky", "kloppenheim_02_4k.hdr"), "/Game/Art/Textures", "T_NightSky")
    picture = unreal.load_asset("/Game/Art/Textures/T_NightSky")
    if picture is None:
        return
    cube = isinstance(picture, unreal.TextureCube)
    picture.set_editor_property("max_texture_size", 2048 if cube else 4096)
    assets.save_loaded_asset(picture)
    unreal.log("DHART sky came in as %s" % type(picture).__name__)
    graph = Graph("M_NightSky", unreal.MaterialShadingModel.MSM_UNLIT, is_sky=True, two_sided=True)
    graph.feed("Sky", graph.node(unreal.MaterialExpressionTextureObjectParameter, parameter_name="Sky", texture=picture,
                                 sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR))
    graph.feed("Energy", graph.node(unreal.MaterialExpressionScalarParameter, parameter_name="Energy", default_value=0.2))
    graph.finish(SKY["cube" if cube else "flat"], {})


def import_cars(slots):
    for name in CARS:
        folder = "/Game/Art/Incoming/" + name
        import_file(os.path.join(UNREAL, "Art", name + ".glb"), folder)
        meshes = [a for a in assets.list_assets(folder, recursive=True) if isinstance(unreal.load_asset(a), unreal.StaticMesh)]
        if len(meshes) != 1:
            problems.append("%s: %d meshes in the file" % (name, len(meshes)))
            continue
        target = "/Game/Art/Cars/" + name
        if assets.does_asset_exist(target):
            assets.delete_asset(target)
        assets.rename_asset(meshes[0].split(".")[0], target)
        mesh = unreal.load_asset(target)
        for index, slot in enumerate(mesh.get_editor_property("static_materials")):
            label = str(slot.get_editor_property("material_slot_name"))
            material = next((m for key, m in slots.items() if label.startswith(key)), None)
            if material is None:
                problems.append("%s: no material for slot %s" % (name, label))
            else:
                mesh.set_material(index, material)
        box = mesh.get_bounding_box()
        unreal.log("DHART %s size %s .. %s, slots %d" % (name, box.min, box.max, len(mesh.get_editor_property("static_materials"))))
        assets.save_loaded_asset(mesh)
    assets.delete_directory("/Game/Art/Incoming")


def main():
    noise = texture(os.path.join(UNREAL, "Art", "macro_noise.png"), "T_Noise", "data")
    sets = {}
    for name in SETS:
        folder = os.path.join(TEXTURES, name)
        sets[name] = [
            texture(os.path.join(folder, "albedo.jpg"), "T_%s_C" % name, "color"),
            texture(os.path.join(folder, "normal.jpg"), "T_%s_N" % name, "normal"),
            texture(os.path.join(folder, "orh.jpg"), "T_%s_R" % name, "data"),
        ]

    dirt = Graph("M_Dirt")
    dirt.feed("UV", dirt.node(unreal.MaterialExpressionTextureCoordinate))
    dirt.feed("World", dirt.node(unreal.MaterialExpressionWorldPosition))
    packed, loose = sets["muddytracks"], sets["ground112"]
    dirt.textures(PackedC=packed[0], PackedN=packed[1], PackedR=packed[2], LooseC=loose[0], LooseN=loose[1], LooseR=loose[2], Noise=noise, Damp=noise)
    dirt.finish(DIRT, SURFACE)

    world = "World.xy * 0.01"
    ground("M_Asphalt", sets["asphalt031"], noise, "UV", "3.0", "float3(0.9, 0.9, 0.92)")
    ground("M_Concrete", sets["concrete034"], noise, "UV", "2.4", "float3(0.82, 0.8, 0.76)")
    ground("M_Fairground", sets["gravel043"], noise, world, "2.2", "float3(0.72, 0.69, 0.66)", "lerp(0.6, 1.0, orh.g)")
    ground("M_Infield", sets["grass004"], noise, world, "2.5", "float3(0.5, 0.55, 0.42)", "lerp(0.85, 1.0, orh.g)")
    ground("M_Stand", sets["concrete034"], noise, BOXED, "2.4", "float3(0.7, 0.69, 0.66)")
    ground("M_Planks", sets["planks023a"], noise, BOXED, "2.0", "float3(0.8, 0.76, 0.7)")
    props(noise)
    fence()
    sky()
    # Stand-ins until the snow track is ported properly.
    ground("M_Snow", sets["ground112"], noise, "UV", "3.0", "0.0 + float3(0.72, 0.76, 0.82)", "0.65")
    ground("M_SnowGround", sets["ground112"], noise, world, "4.0", "0.0 + float3(0.85, 0.88, 0.93)", "0.75")

    color = unreal.LinearColor
    slots = {
        "Paint": car_part("M_CarPaint", noise, color(0.42, 0.045, 0.03), "0.38", "0.25", "1.0", coat=True),
        "Primer": car_part("M_CarPrimer", noise, color(0.9, 0.9, 0.9), "0.75", "0.0", "1.0"),
        "Rust": car_part("M_CarRust", noise, color(0.2, 0.075, 0.03), "0.9", "0.0", "0.6"),
        "Chrome": car_part("M_CarChrome", noise, color(0.9, 0.9, 0.9), "0.16", "1.0", "0.5"),
        "Trim": car_part("M_CarTrim", noise, color(1.0, 1.0, 1.0), "0.7", "0.0", "0.5"),
        "Cab": car_part("M_CarCab", noise, color(1.0, 1.0, 1.0), "0.8", "0.0", "0.3"),
        "Tyre": car_part("M_CarTyre", noise, color(0.02, 0.019, 0.018), "0.9", "0.0", "0.5", base="Tint"),
        "Rim": car_part("M_CarRim", noise, color(0.35, 0.35, 0.36), "0.45", "0.6", "0.6", base="Tint"),
        "Lamps": lamps(noise),
    }
    import_cars(slots)
    for problem in problems:
        unreal.log_error("DHART " + problem)
    unreal.log("DHART finished with %d problems" % len(problems))


main()
