from PIL import Image
W,H=1280,800
D='/home/claude/rt/bin/64bit/'
def load(n): return Image.frombytes('RGBA',(W,H),open(D+f'frame_{n}.rgba','rb').read())
def near(a,b,t): return all(abs(i-j)<=t for i,j in zip(a[:3],b[:3]))
res=[]
def check(n,ok,d=""): res.append(ok); print(("PASS " if ok else "FAIL ")+n+("  "+d if d else ""))
sp=load('spot'); p=sp.getpixel((900,620))
check("OBS video path: spotlight ring has the exact colour (yellow @ 60 %)", near(p,(173,173,20),12), str(p))
check("OBS video path: ring centre is empty", near(sp.getpixel((900,600)),(51,51,51),4))
r=load('ripple')
red=sum(1 for y in range(220,380) for x in range(320,480) if (lambda q:q[0]-q[1]>45 and q[0]-q[2]>45)(r.getpixel((x,y))))
check("OBS video path: click ripple renders", red>150, f"{red} red px")
o=load('osd')
navy=sum(1 for y in range(670,780) for x in range(440,840) if (lambda q:q[2]-q[0]>8 and q[0]<70)(o.getpixel((x,y))))
check("OBS video path: keystroke box renders", navy>600, f"{navy} navy px")
print("SUMMARY %d/%d"%(sum(res),len(res)))
print("--- extra regression frames ---")
res2=[]
def c2(n,ok,d=""): res2.append(ok); print(("PASS " if ok else "FAIL ")+n+("  "+d if d else ""))
isred=lambda q: q[0]-q[1]>45 and q[0]-q[2]>45
def stroke(im): return sum(1 for y in range(180,330) for x in range(180,440) if isred(im.getpixel((x,y))))
a=stroke(load('annot')); u=stroke(load('annot_undone'))
c2("annotation stroke drawn into the video (hotkey toggle + drag)", a>300, f"{a} px")
c2("annotation undo hotkey removes it", u<30, f"{u} px")
ov=load('overlay')
c2("overlay source: transparent where nothing is drawn", ov.getpixel((100,100))[3]==0)
mx=max(ov.getpixel((640+dx,400+dy))[3] for dy in range(-30,31,3) for dx in range(-30,31,3))
c2("overlay source: spotlight has alpha", mx>40, f"max alpha {mx}")
print("SUMMARY2 %d/%d"%(sum(res2),len(res2)))
