"""Generate a direct-entry PS3 test of all VMX byte lanes and adjacent guards."""
import subprocess
from pathlib import Path
code=['.text','.global _start','_start:', 'lis 21,1','lvx 2,0,21','li 0,19']
for lane in range(16):
    for zero in [False,True]:
        offset=32+lane*32+lane
        code+=['lis 21,1',f'addi 21,21,{offset if zero else offset-112}', 'li 3,112',
               'stvebx 2,0,21' if zero else '.long 0x7c43a90e','lis 21,1']
        for d in [-1,0,1]:
            code += [f'lbz 4,{offset+d}(21)',f'cmpldi 4,{165 if d else 16+lane}','bne bad']
        code+=['li 4,165',f'stb 4,{offset}(21)']
code+=['li 3,0','addi 4,21,560','li 5,12','addi 6,21,576','li 11,403','sc','blr','bad: .long 0xffffffff','.data','.byte '+','.join(map(str,range(16,32))),'.fill 544,1,165','.ascii "STVEBX PASS\\n"','.space 32']
Path('build/stvebx.s').write_text('\n'.join(code)+'\n')
subprocess.run('powerpc64-linux-gnu-as -mbig -mppc64 -maltivec -o build/stvebx.o build/stvebx.s'.split(),check=True)
subprocess.run('powerpc64-linux-gnu-ld -m elf64ppc -T ../ppe.ld -o build/stvebx.elf build/stvebx.o'.split(),check=True)
