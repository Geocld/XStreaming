"""Generate the Vulkan table and private SPIR-V headers, not a second loader."""
from pathlib import Path
import re
import subprocess
import sys


compiler, output = sys.argv[1:]
root = Path(__file__).parent / 'upstream'
out = Path(output)
(out / 'shaders').mkdir(exist_ok=True, parents=True)
# Compose the HUD pass at build time, keeping the pinned upstream sources intact.
for source in sorted((root / 'include/shaders').glob('*.comp')):
    var = source.stem + '_comp'
    if source.name == 'dis_interpolate.comp':
        shader = source.read_text(encoding='utf-8')
        marker = '    imageStore(outImage, pix, vec4(result, 1.0));'
        if shader.count(marker) != 1:
            raise ValueError('Unexpected WFG interpolation shader')
        source = out / source.name
        hud = (root.parent / 'hud.glsl').read_text(encoding='utf-8')
        source.write_text(shader.replace(marker, hud + marker), encoding='utf-8')
    words = subprocess.check_output([compiler, '--target-env=vulkan1.1', '-O', '-mfmt=c',
                                     str(source), '-o', '-'], text=True)
    (out / 'shaders' / (var + '.spv.h')).write_text(
        f'static const uint32_t {var}[] = {words};\nstatic const size_t {var}_size = sizeof({var});\n')

keys = sorted(set(re.findall(r'vkd\.(\w+)', (root / 'src/vkr_dis.c').read_text(encoding='utf-8'))))
with (out / 'vk_dispatch.h').open('w') as f:
    f.write('#pragma once\n#include <volk.h>\n#include <stddef.h>\n')
    f.write('struct WfgDispatch {\n')
    for key in keys:
        f.write(f'    PFN_vk{key} {key};\n')
    f.write('};\nstruct WfgInstanceDispatch {\n')
    for key in keys:
        if key.startswith('GetPhysicalDevice') or key == 'GetDeviceProcAddr':
            f.write(f'    PFN_vk{key} {key};\n')
    f.write('};\n#ifdef __cplusplus\nextern "C" {\n#endif\nextern struct WfgDispatch vkd;\n')
    f.write('#ifdef __cplusplus\n}\ninline bool bindWfgDispatch(const WfgInstanceDispatch& instance, const VolkDeviceTable& fn) {\n')
    for key in keys:
        source = (
            f'instance.{key}'
            if key.startswith('GetPhysicalDevice') or key == 'GetDeviceProcAddr'
            else f'fn.vk{key}'
        )
        f.write(f'    if (!(vkd.{key} = {source})) return false;\n')
    f.write('    return true;\n}\n#endif\n')
