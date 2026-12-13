from pathlib import Path
base=Path('transform.s').read_text()
for name,body in {
 'mix':''' shli $37,$127,13
 xor $127,$127,$37
 rotmi $44,$127,-17
 xor $127,$127,$44
 shli $37,$127,5
 xor $127,$127,$37''',
 'logic':''' roti $88,$127,11
 and $32,$88,$14
 andc $40,$127,$14
 or $127,$40,$32
 sf $127,$13,$127
 xori $127,$127,123''',
 'branch':''' andi $26,$127,1
 brz $26,even
 ai $127,$127,47
 br joined
even:
 xori $127,$127,-137
joined:
 roti $127,$127,5
 a $127,$127,$14''',
 'compare':''' roti $91,$127,23
 clgt $40,$127,$91
 and $20,$40,$14
 xor $127,$127,$20
 a $127,$127,$91
 ori $127,$127,2'''
}.items():
 Path(name+'.s').write_text(base.split('inner:')[0]+'inner:\n'+body+'\n ai $15,'+base.split(' ai $15,')[1])
