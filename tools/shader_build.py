"""Compile validated OMG shader variants and publish their ABI manifest."""
from collections import defaultdict
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

# Input and output vector dimensions in location order, bindings, push block.
VARYINGS = [3, 3, 3, 4, 2, 4, 2, 4, 4]
CONTRACT = {
    "triangle.vert": ([], [3], [], False),
    "triangle.frag": ([3], [4], [], False),
    "shadow.vert": ({0: 3, 3: 2, 6: 4, 7: 4, 8: 4, 9: 4}, [3], [0], True),
    "shadow_cutout.vert": ({0: 3, 3: 2, 4: 2, 6: 4, 7: 4, 8: 4, 9: 4}, [3, 3], [0], True),
    "shadow_cutout.frag": ([3, 3], [], [0, 1], True),
    "mesh_cutout.frag": (VARYINGS, [4, 4], [0, 1, 2, 3, 7], True),
    "coverage.frag": ([3], [], [0], True),
    "transition.frag": (VARYINGS, [4, 4], [0, 1, 2, 3, 7], True),
    "mesh.vert": ([3, 3, 3, 2, 2, 4, 4, 4, 4, 4], VARYINGS, [0], True),
    "mesh.frag": (VARYINGS, [4, 4], [0, 1, 2, 3, 7], True),
    "home.frag": (VARYINGS, [4, 4], [0, 1, 2, 3, 7], True),
    "home_transition.frag": (VARYINGS, [4, 4], [0, 1, 2, 3, 7], True),
    "overlay.vert": ([], [], [], True),
    "overlay.frag": ([], [4], [5], True),
    "tone.vert": ([], [], [], False),
    "tone.frag": ([], [4], [0, 4], False),
    "walk_tone.frag": ([], [4], [0, 4, 6, 8], False),
}


SKINNED = {"mesh_skin.vert": "material/mesh.vert",
           "shadow_skin.vert": "shadow/shadow.vert",
           "shadow_cutout_skin.vert": "shadow/shadow.vert"}
for variant in SKINNED:
    inputs, outputs, bindings, push = CONTRACT[variant.replace("_skin", "")]
    attributes = dict(inputs) if isinstance(inputs, dict) else dict(enumerate(inputs))
    CONTRACT[variant] = (attributes | {10: "uvec4", 11: 4}, outputs, [*bindings, 9], push)


def reflect(name, assembly):
    """Read only the subset of SPIR-V types supported by our pipeline layout."""
    decorations = defaultdict(dict)
    members = defaultdict(dict)
    ops = {}
    for line in assembly.splitlines():
        tokens = line.split()
        if tokens[:1] == ["OpDecorate"]:
            decorations[tokens[1]][tokens[2]] = tokens[3:]
        elif tokens[:1] == ["OpMemberDecorate"]:
            members[tokens[1], int(tokens[2])][tokens[3]] = tokens[4:]
        elif tokens[1:2] == ["="]:
            ops[tokens[0]] = tokens[2:]

    def require(condition, message):
        if not condition:
            raise ValueError(f"{name} ABI mismatch: {message}")

    if name.endswith(".frag"):
        cutout = "OpTerminateInvocation" in assembly or "OpKill" in assembly
        masked = {"transition.frag", "home_transition.frag", "coverage.frag",
                  "mesh_cutout.frag", "shadow_cutout.frag"}
        require(cutout == (name in masked), "unexpected coverage path")

    def vector(t):
        op = ops[t]
        require(op[0] == "OpTypeVector" and ops[op[1]] == ["OpTypeFloat", "32"], f"float vector {t}")
        return int(op[2])

    def fixed_array(t, length, stride):
        a = ops[t]
        require(a[0] == "OpTypeArray" and ops[a[2]][-1] == str(length)
                and decorations[t].get("ArrayStride") == [str(stride)],
                f"{length} elements, stride {stride}")
        return a[1]

    def block(t, offsets, matrices=0, scene=False, packed=False, volume=False):
        op = ops[t]
        require(op[0] == "OpTypeStruct" and len(op) == len(offsets) + 1, f"block {t}")
        for i, (member, offset) in enumerate(zip(op[1:], offsets)):
            layout = members[t, i]
            require(layout.get("Offset") == [str(offset)], f"field {i}, expected offset {offset}")
            if i < matrices:
                matrix = ops[member]
                require(matrix[0] == "OpTypeMatrix" and matrix[2] == "4" and vector(matrix[1]) == 4
                        and "ColMajor" in layout and layout.get("MatrixStride") == ["16"], "column mat4")
            elif packed and i == len(offsets) - 1:
                v = ops[member]
                require(v[0] == "OpTypeVector" and v[2] == "4" and
                        ops[v[1]] == ["OpTypeInt", "32", "0"], "packed environment samples")
            elif scene and i == len(offsets) - 2:
                block(fixed_array(member, 16, 64), [0, 16, 32, 48])
            elif scene and i == len(offsets) - 1:
                block(fixed_array(member, 16, 208), [0, 16, 112, 144, 160, 176, 192], volume=True)
            elif volume and i in (1, 2):
                item = fixed_array(member, 6 if i == 1 else 2, 16)
                require(vector(item) == 4, "rectangle and height vectors")
            else:
                require(vector(member) == 4, f"vec4 field {i}")

    io = {"Input": {}, "Output": {}}
    bindings = []
    push = False
    for ident, op in ops.items():
        if op[0] != "OpVariable" or op[2] in ("Function", "Private"):
            continue
        storage = op[2]
        t = ops[op[1]][2]
        attrs = decorations[ident]
        if storage in io:
            if "Location" in attrs:
                location = int(attrs["Location"][0])
                if name in SKINNED and storage == "Input" and location == 10:
                    v = ops[t]
                    require(v[0] == "OpTypeVector" and v[2] == "4" and
                            ops[v[1]] == ["OpTypeInt", "32", "0"], "unsigned joint indices")
                    io[storage][location] = "uvec4"
                else:
                    io[storage][location] = vector(t)
        elif storage == "PushConstant":
            block(t, [0, 64, 80, 96, 112], matrices=1, packed=True)
            push = True
        else:
            require(attrs.get("DescriptorSet") == ["0"] and "Binding" in attrs, f"set 0 for {ident}")
            binding = int(attrs["Binding"][0])
            bindings.append(binding)
            if binding == 0:
                require(storage == "Uniform", "scene uniform")
                block(t, [0, 64, 128, 144, 160, 176, 192, 208, 224, 240, 256, 272, 288, 304, 320, 336, 352, 368, 1392],
                      matrices=2, scene=True)
            elif binding == 9:
                layout = members[t, 0]
                require(storage == "StorageBuffer" and ops[t][0] == "OpTypeStruct" and
                        len(ops[t]) == 2 and layout.get("Offset") == ["0"] and "NonWritable" in layout
                        and "ColMajor" in layout and layout.get("MatrixStride") == ["16"], "skin palette")
                array = ops[t][1]
                require(ops[array][0] == "OpTypeRuntimeArray" and
                        decorations[array].get("ArrayStride") == ["64"], "joint stride")
                matrix = ops[ops[array][1]]
                require(matrix[0] == "OpTypeMatrix" and matrix[2] == "4" and
                        vector(matrix[1]) == 4, "joint mat4")
            elif binding == 5:
                block_type = ops[t]
                require(storage == "StorageBuffer" and block_type[0] == "OpTypeStruct" and
                        len(block_type) == 2 and members[t, 0].get("Offset") == ["0"] and
                        "NonWritable" in members[t, 0], "read-only overlay block")
                pixels = ops[block_type[1]]
                require(pixels[0] == "OpTypeRuntimeArray" and
                        decorations[block_type[1]].get("ArrayStride") == ["4"] and
                        ops[pixels[1]] == ["OpTypeInt", "32", "0"], "RGBA8 overlay")
            else:
                require(storage == "UniformConstant" and ops[t][0] == "OpTypeSampledImage", "sampler")
                image = ops[ops[t][1]]
                require(image[2:] == ["2D", "0", "0", "0", "1", "Unknown"]
                        and ops[image[1]] == ["OpTypeFloat", "32"], "sampler2D")
    inputs, outputs, expected, has_push = CONTRACT[name]
    require(io == {"Input": inputs if isinstance(inputs, dict) else dict(enumerate(inputs)), "Output": dict(enumerate(outputs))}, f"I/O {io}")
    require(sorted(bindings) == expected and push == has_push, f"bindings {bindings}, push={push}")
    return {**io, "bindings": sorted(bindings), "push": push}


def build(output, compiler, validator, disassembler, radius, *sources):
    out = Path(output)
    cache = out.parent / "shader-cache"
    cache.mkdir(exist_ok=True)
    out.mkdir(exist_ok=True)
    target = "--target-env=vulkan1.3"
    version = subprocess.check_output([compiler, "--version"], text=True).strip()
    manifest = {"abi": 23, "compiler": version, "target": target, "modules": {}}
    with TemporaryDirectory(dir=out) as temp:
        transitions = {"transition.frag": "material/mesh.frag",
                       "home_transition.frag": "material/home.frag"}
        cutouts = {"mesh_cutout.frag": "material/mesh.frag",
                   "shadow_cutout.vert": "shadow/shadow.vert"}
        for source in (*sources, *transitions, *cutouts, *SKINNED):
            name = Path(source).name
            flags = [target, "-I."]
            if name in SKINNED:
                source = SKINNED[name]
                flags.append("-DOMG_SKIN")
                if name == "shadow_cutout_skin.vert":
                    flags.append("-DOMG_ALPHA_CUTOUT")
            elif name in transitions:
                # Keep discard out of the full-coverage pipeline for early Z.
                source = transitions[name]
                flags.append("-DOMG_TRANSITION")
            elif name in cutouts:
                source = cutouts[name]
                flags.append("-DOMG_ALPHA_CUTOUT")
            if source in transitions.values():
                flags.append(f"-DPCF_RADIUS={radius}")
            expanded = subprocess.check_output([compiler, *flags, "-E", source])
            key = sha256(json.dumps([manifest["abi"], version, source, flags]).encode() + expanded).hexdigest()
            cached = cache / (key + ".spv")
            staged = Path(temp) / (name + ".spv")
            if cached.exists():
                staged.write_bytes(cached.read_bytes())
            else:
                stage = "-fshader-stage=" + Path(source).suffix[1:]
                subprocess.run([compiler, target, stage, "-", "-o", staged], input=expanded, check=True)
            subprocess.run([validator, "--target-env", "vulkan1.3", staged], check=True)
            assembly = subprocess.check_output([disassembler, "--raw-id", staged], text=True)
            manifest["modules"][name] = dict(reflect(name, assembly), key=key, flags=flags,
                                             sha256=sha256(staged.read_bytes()).hexdigest())
            if not cached.exists():
                pending = Path(temp) / "cache.tmp"
                pending.write_bytes(staged.read_bytes())
                pending.replace(cached)

        # Publish only after every module passes. Runtime watches the manifest.
        if set(manifest["modules"]) != CONTRACT.keys():
            raise ValueError("incomplete shader generation")
        for path in Path(temp).iterdir():
            path.replace(out / path.name)
        marker = Path(temp) / "manifest.json"
        marker.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
        marker.replace(out / marker.name)


if __name__ == "__main__":
    build(*sys.argv[1:])
