# SPDX-License-Identifier: GPL-3.0-or-later
"""Compiles the HLSL of every material that Scripts/import_art.py makes, without Unreal:

    python unreal/Tests/check_shaders.py path/to/dxc

dxc is Microsoft's (https://github.com/microsoft/DirectXShaderCompiler/releases). import_art.py
runs against a stand-in for Unreal's Python, and each block of code goes to the compiler as
the function Unreal would make of it. That finds typing mistakes, missing inputs and wrong
types. It doesn't show what a material looks like, nor whether Unreal likes its settings.
"""
import concurrent.futures
import os
import subprocess
import sys
import tempfile
import types
import unittest.mock

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "..", "Scripts", "import_art.py")

# What a node gives by its first output.
GIVES = {
    "TextureCoordinate": "float2", "WorldPosition": "float3", "LocalPosition": "float3", "PreSkinnedPosition": "float3", "PreSkinnedNormal": "float3", "VertexNormalWS": "float3",
    "PixelNormalWS": "float3", "Transform": "float3", "CameraPositionWS": "float3", "CameraVectorWS": "float3", "ActorPositionWS": "float3", "ObjectPositionWS": "float3",
    "VertexColor": "float3", "VectorParameter": "float3", "PerInstanceCustomData3Vector": "float3", "AppendVector": "float4",
    "ParticleColor": "float3", "SkyAtmosphereLightDirection": "float3", "DynamicParameter": "float4", "Constant3Vector": "float3",
}
OUTPUT = {"A": "float", "R": "float", "G": "float", "B": "float", "RGBA": "float4", "RGB": "float3"}

# As much of Unreal's shader code as the blocks use.
UNREAL = """
struct FView { float GameTime; float RealTime; float DeltaTime; float3 PreViewTranslation; float4 ViewSizeAndInvSize; float MaterialTextureMipBias; uint StateFrameIndexMod8; float4x4 ViewToClip; };
struct FParameters { float3 CameraVector; float3 WorldNormal; float3x3 TangentToWorld; float4 SvPosition; float TwoSidedSign; };
static FView View = (FView)0;
static FView ResolvedView = (FView)0;
float InterleavedGradientNoise(float2 At, float Frame) { return frac(52.9829189 * frac(dot(At + Frame * 5.588238, float2(0.06711056, 0.00583715)))); }
#define Texture2DSample(T, S, At) T.Sample(S, At)
#define Texture2DSampleLevel(T, S, At, L) T.SampleLevel(S, At, L)
#define Texture2DSampleGrad(T, S, At, X, Y) T.SampleGrad(S, At, X, Y)
#define Texture2DSampleBias(T, S, At, B) T.SampleBias(S, At, B)
#define TextureCubeSample(T, S, At) T.Sample(S, At)
#define TextureCubeSampleLevel(T, S, At, L) T.SampleLevel(S, At, L)
#define MaterialFloat float
#define MaterialFloat2 float2
#define MaterialFloat3 float3
#define MaterialFloat4 float4
#define PIXELSHADER 1
float4 UnpackNormalMap(float4 At) { float2 n = At.xy * 2.0 - 1.0; return float4(n, sqrt(saturate(1.0 - dot(n, n))), 1.0); }
float3 TransformTangentVectorToWorld(float3x3 M, float3 V) { return mul(V, M); }
float3 TransformWorldVectorToTangent(float3x3 M, float3 V) { return mul(M, V); }
"""


def blocks():
    """[(material, inputs, outputs, code, whether it moves corners)] of the whole script."""
    unreal = unittest.mock.MagicMock()
    unreal.Paths.convert_relative_path_to_full.side_effect = lambda path: os.path.abspath(os.path.join(HERE, ".."))
    unreal.EditorAssetLibrary.list_assets.return_value = []
    unreal.EditorAssetLibrary.does_asset_exist.return_value = False
    unreal.SystemLibrary.get_command_line.return_value = ""
    unreal.MaterialEditingLibrary.recompile_material.return_value = []
    unreal.CustomMaterialOutputType.CMOT_FLOAT1 = "float"
    unreal.CustomMaterialOutputType.CMOT_FLOAT2 = "float2"
    unreal.CustomMaterialOutputType.CMOT_FLOAT3 = "float3"
    unreal.CustomMaterialOutputType.CMOT_FLOAT4 = "float4"
    # The script asks what is one of these, so they're real classes; any property's name stands for itself.
    named = type("Named", (type,), {"__getattr__": lambda self, key: key})
    for name in ("StaticMesh", "TextureCube", "Texture2D", "MaterialProperty"):
        setattr(unreal, name, named(name, (), {}))
    sys.modules["unreal"] = unreal
    with open(SCRIPT, encoding="utf-8") as file:
        text = file.read()
    start, _, end = text.rpartition("\nmain()")
    if end.strip():
        raise SystemExit("import_art.py no longer ends in main()")
    made = types.ModuleType("import_art")
    made.__file__ = SCRIPT
    exec(compile(start, SCRIPT, "exec"), made.__dict__)
    found = []
    kinds = {}

    def node(self, kind, **properties):
        # MagicMock names its children, so the class says what it is.
        it = unittest.mock.MagicMock()
        kinds[id(it)] = (kind, properties, it)
        return it

    def block(self, code, outputs, returned):
        inputs = []
        for name, source, output in self.inputs:
            kind, properties, _ = kinds.get(id(source), (None, {}, None))
            label = str(kind).split("MaterialExpression")[-1].split("'")[0] if kind is not None else ""
            if "TextureObject" in label:
                inputs.append((name, "Cube" if "cube" in str(properties.get("texture", "")).lower() else "Texture"))
            else:
                inputs.append((name, OUTPUT.get(output) or GIVES.get(label, "float")))
        kind = str(kinds.get(id(returned), ("",))[0])
        moves = returned == "MP_WORLD_POSITION_OFFSET" or "VertexInterpolator" in kind
        found.append((self.name, inputs, {name: kind for name, (kind, _) in outputs.items()}, code, moves))

    made.Graph.node = node
    made.Graph.block = block
    made.copy_sounds = made.import_clod = lambda: None
    made.import_file = lambda *a, **k: ["x"]
    made.texture = lambda *a, **k: unittest.mock.MagicMock()
    made.everything()
    return found


def function(inputs, outputs, code, moves):
    """As Unreal writes it: every input an argument, every further output an inout."""
    given, args = ["float4 At : %s" % ("POSITION" if moves else "SV_Position")], ["Parameters"]
    globals_, params = [], ["FParameters Parameters"]
    for index, (name, kind) in enumerate(inputs):
        if kind in ("Texture", "Cube"):
            type_ = "Texture2D" if kind == "Texture" else "TextureCube"
            globals_ += ["%s G%d; SamplerState G%dSampler;" % (type_, index, index)]
            params += ["%s %s" % (type_, name), "SamplerState %sSampler" % name]
            args += ["G%d" % index, "G%dSampler" % index]
        else:
            globals_.append("%s G%d;" % (kind, index))
            params.append("%s %s" % (kind, name))
            args.append("G%d" % index)
    out = ["%s O_%s = (%s)0;" % (kind, name, kind) for name, kind in outputs.items()]
    params += ["inout %s %s" % (kind, name) for name, kind in outputs.items()]
    args += ["O_" + name for name in outputs]
    total = " + ".join(["Got"] + ["dot(O_%s, 1.0).xxx" % name if kind != "float" else "O_%s.xxx" % name for name, kind in outputs.items()])
    # Varying, or derivatives would be nothing.
    vary = "Parameters.SvPosition = At;"
    return "\n".join([UNREAL, *globals_, "float3 Block(%s)\n{\n#line 1\n%s\n}" % (", ".join(params), code),
                      "float4 main(%s) : %s\n{\nFParameters Parameters = (FParameters)0; %s\n%s\nfloat3 Got = Block(%s);\nreturn float4(%s, 1.0);\n}"
                      % (", ".join(given), "SV_Position" if moves else "SV_Target", vary, "\n".join(out), ", ".join(args), total)])


def check(dxc, item):
    name, inputs, outputs, code, moves = item
    with tempfile.NamedTemporaryFile("w", suffix=".hlsl", encoding="utf-8") as file:
        file.write(function(inputs, outputs, code, moves))
        file.flush()
        done = subprocess.run([dxc, "-T", "vs_6_6" if moves else "ps_6_6", "-E", "main", "-HV", "2021", "-Wno-parameter-usage", "-Fo", os.devnull, file.name], capture_output=True, text=True)
    return name, done.returncode, done.stderr.strip()


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    found = blocks()
    bad = 0
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for name, code, said in pool.map(lambda item: check(sys.argv[1], item), found):
            if code:
                bad += 1
                print("FAILED %s\n%s\n" % (name, said))
    print("%d blocks of %d materials, %d don't compile" % (len(found), len({item[0] for item in found}), bad))
    return 1 if bad or not found else 0


if __name__ == "__main__":
    sys.exit(main())
