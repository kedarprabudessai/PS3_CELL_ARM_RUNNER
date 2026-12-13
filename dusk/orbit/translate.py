"""Decode a constrained RSX program in logical word order, before guest packing."""
import json

# DP4 o[0].xyzw (one component per row), MOV diffuse, MOV tex0.
VP = [
    (0x401f9c6c, 0x01c0000d | row << 12, 0x8106c0c0, 0x1f80 | 0x10000 >> row)
    for row in range(4)
] + [
    (0x401f9c6c, 0x0040030d, 0x81000000, 0x1ff84),
    (0x401f9c6c, 0x0040080d, 0x81000000, 0x1ff9d),
]
# TEX R0, tex0, unit0 / MUL R0, R0, diffuse
FP = [(0x17009e00, 0x1dc801, 0, 0), (0x02003e01, 0x1dc800, 0x1c801, 0)]
V = """#version 300 es
layout(location=0) in vec4 p;
layout(location=1) in vec4 color;
layout(location=2) in vec4 uv;
uniform vec4 rows[4];
out vec4 diffuse, tex0;
void main(){
"""
F = """#version 300 es
precision highp float;
in vec4 diffuse, tex0;
uniform highp sampler2D unit0;
out vec4 R0;
void main(){
"""


def check(ok):
    if not ok:
        raise ValueError("unsupported or incomplete RSX program")


def translate(vp, fp):
    v, f = V, F
    written = set()
    for i, (a, b, c, d) in enumerate(vp):
        check(a == 0x401f9c6c and d & 1 == (i == len(vp)-1))
        op, attr, row = b >> 22, b >> 8 & 15, b >> 12 & 1023
        dst, mask = d >> 2 & 31, d >> 13 & 15
        check(b & 255 == 13 and d & ~0x1e07d == 0x1f80)
        if op == 7:
            check(c == 0x8106c0c0 and attr == dst == 0 and row < 4 and mask in (8,4,2,1))
            target = 'gl_Position.' + 'xyzw'[(8,4,2,1).index(mask)]
            # Explicit W-to-X accumulation matched the matrix reference on
            # this GLES driver. Other compilers may reassociate the sum.
            expr = ' + '.join(f'p.{k} * rows[{row}].{k}' for k in 'wzyx')
        else:
            check(op == 1 and row == 0 and c == 0x81000000 and mask == 15)
            check(dst in (1,7) and attr in (3,8))
            target, expr = {1:'diffuse',7:'tex0'}[dst], {3:'color',8:'uv'}[attr]
        check(target not in written)
        written.add(target)
        v += f'{target} = {expr};\n'
    check(len(written) == 6 and len(fp) in (1,2))
    for i, (a,b,c,d) in enumerate(fp):
        check(a & 1 == (i == len(fp)-1) and d == 0)
        if i == 0:
            check(a >> 1 == 0x17009e00 >> 1 and b == 0x1dc801 and c == 0)
            f += 'R0 = texture(unit0, tex0.xy);\n'
        else:
            check(a in (0x02003e01,0x03003e01) and b == 0x1dc800 and c == 0x1c801)
            f += 'R0 *= diffuse;\n' if a == 0x02003e01 else 'R0 += diffuse;\n'
    return v+'}', f+'}'


if __name__ == '__main__':
    vs, fs = translate(VP, FP)
    for bad in (VP[:-1], VP[1:], VP + VP, [(0,0,0,0)] + VP[1:]):
        try:
            translate(bad, FP)
        except ValueError:
            continue
        raise RuntimeError('invalid VP accepted')
    for bad in ([], FP[:1], FP[::-1], [FP[0], (1,0,0,0)]):
        try:
            translate(VP, bad)
        except ValueError:
            continue
        raise RuntimeError('invalid FP accepted')
    refv = V + 'gl_Position=p*mat4(rows[0],rows[1],rows[2],rows[3]); diffuse=color; tex0=uv;}'
    reff = F + 'R0=diffuse*texture(unit0,tex0.xy);}'
    _, add = translate(VP, [FP[0], (0x03003e01, *FP[1][1:])])
    print('#ifdef TIDE')
    for name, code in [('addfs',add),('addref',reff.replace('diffuse*','diffuse+'))]:
        print('static const char *'+name+'='+json.dumps(code)+';')
    print('#endif')
    for name, code in zip(('vs','fs','refv','reff'), (vs,fs,refv,reff)):
        print('static const char *'+name+'='+json.dumps(code)+';')
