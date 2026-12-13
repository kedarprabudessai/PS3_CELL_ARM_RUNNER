import math as m,random,struct
random.seed(19)
layers=[[] for _ in range(6)]
def tri(a,b,c,*colors):
 for (x,y),color in zip((a,b,c),colors if len(colors)==3 else colors*3):
  layers[l].append(struct.pack('>8f',(x-640)/640,(y-360)/360,0,1,*[k/255 for k in bytes.fromhex(color)],1))
def box(x,y,w,h,a,b):
 tri((x,y),(x+w,y),(x,y+h),a,a,b);tri((x+w,y),(x+w,y+h),(x,y+h),a,b,b)
l=0
box(-150,-50,1580,380,'100d3c','db4c85');box(-150,330,1580,180,'db4c85','ffad76');box(-150,510,1580,300,'fb967d','362161')
for i in range(76):
 x=random.randrange(1280);y=random.randrange(190);k=random.uniform(.45,1.9)
 box(x,y,k,k,'ffe7d1','efbcff')
l=1
for i in range(80):
 a,b=[2*m.pi*j/80 for j in [i,i+1]]
 def point(t):return (730+134*m.cos(t),299+134*m.sin(t))
 tri((730,299),point(a),point(b),'ffdb8a',*['fff7b2' if m.sin(j)<0 else 'ff9961' for j in [a,b]])
for j in range(8):
 y=305+j*15;h=2+j*.65;w=m.sqrt(134**2-(y-299)**2)
 box(730-w,y,w*2,h,'e96977','e96977')
for j in range(14):
 x=random.randrange(50,1210);y=random.randrange(212,330);box(x,y,random.randrange(10,100),1.5,'ffd0c2','ff936c')
for l in [2,3,4]:
 a,b,c,d=[('774480','b8598a','613876','e99398'),('432f70','743971','37295f','9f5082'),('211d4c','4b295f','1b183f','693777')][l-2]
 ybase=455+(l-2)*60
 def yy(x):return ybase-(abs(x-730)/600)**1.5*175+random.randrange(-30,20)
 x=-200;y=yy(x)
 for i in range(30):
  X=x+60;Y=yy(X);p=(x+36,min(y,Y)-random.randrange(10,90))
  tri((x,y),p,(X,Y),a,d,b);tri((x,y),(X,Y),(x,805),a,c,b);tri((X,Y),(X,805),(x,805),c,b,b)
  tri((x,y),p,(p[0]-6,p[1]+22),d,d,b)
  x,y=X,Y
l=5
for side in [0,1]:
 for j in range(18):
  x=(-100+42*j) if side==0 else (1380-42*j)
  y=590+j*7;h=random.randrange(77,230)*(1-j/21)
  for k in range(3):
   w=h*(.14+.045*k);t=y-h+k*h*.22
   tri((x,t),(x-w,t+h*.6),(x+w,t+h*.6),'0d102e')
  box(x-3,y,7,170,'0d102e','0d102e') if False else None
for i in range(22):
 x=-160+i*80
 tri((x,805),(x,540+min(i,21-i)*14),(x+160,805),'090d27')
 tri((x,805),(x-160,805),(x,540+min(i,21-i)*14),'090d27')
with open('world.bin','wb') as f:
 for layer in layers:
  assert len(layer)<=504
  pad=struct.pack('>8f',0,0,0,1,0,0,0,1)
  f.write((bytes(16)+b''.join(layer)+pad*(504-len(layer))).ljust(16384,b'\0'))
 for i in range(120):
  t=2*m.pi*i/120
  for j in range(6):f.write(struct.pack('>ff',m.sin(t)*[0,8,17,30,45,65][j]/640,(m.cos(t)*15 if j==1 else 0)/360))
