"""Translate a big-endian SPU SHUFB instruction to an AArch64 fragment.
x3 addresses 128 16-byte registers in guest byte order. v4 and v5 are constants.
"""
def lower(raw, bounded=False):
    w=int.from_bytes(raw,'big')
    if len(raw)!=4 or w>>28!=0xb: raise ValueError("expected SHUFB")
    t,b,a,c=[(w>>shift)&127 for shift in (21,14,7,0)]
    ops=[f'ldr q{i},[x3,#{16*r}]' for i,r in enumerate((a,b,c))]
    if bounded:
        ops+=['tbl v7.16b,{v0.16b,v1.16b},v2.16b']
    else:
        ops+=['and v6.16b,v2.16b,v4.16b',
              'tbl v7.16b,{v0.16b,v1.16b},v6.16b',
              'ushr v8.16b,v2.16b,#5',
              'tbl v9.16b,{v5.16b},v8.16b',
              'orr v7.16b,v7.16b,v9.16b']
    return '\n'.join(ops+[f'str q7,[x3,#{16*t}]'])
if __name__=='__main__':
    # Fixed test words: SHUFB r127,r5,r9,r127 and SHUFB r5,r5,r9,r127
    for name,word in [('general','bfe242ff'),('bounded','b0a242ff')]:
        with open(name+'.inc','w') as f: print(lower(bytes.fromhex(word),name=='bounded'),file=f)
