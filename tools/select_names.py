# Makes src/machine/select_names.inc: the select's names for the Secret characters, pictures from Liberation Sans
# Bold Italic (SIL OFL 1.1). Run once by hand: python3 tools/select_names.py 20 1.5 (cap height, tracking); not at build.
import sys
from PIL import Image, ImageDraw, ImageFont
F='/usr/share/fonts/truetype/liberation/LiberationSans-BoldItalic.ttf'
CAP=int(sys.argv[1]) if len(sys.argv)>1 else 15; TRACK=float(sys.argv[2]) if len(sys.argv)>2 else 2.0; K=8
def render(text):
    f=ImageFont.truetype(F, 100)
    # font size for a cap height of CAP*K pixels
    bb=f.getbbox('H'); size=100*CAP*K/(bb[3]-bb[1]); f=ImageFont.truetype(F, int(round(size)))
    x=20; im=Image.new('L',(4000,CAP*K*3),0); d=ImageDraw.Draw(im)
    top=f.getbbox('H')[1]
    for ch in text:
        d.text((x, CAP*K - top), ch, fill=255, font=f)
        x+=f.getlength(ch)+TRACK*K
    im=im.crop(im.getbbox())
    w=(im.width+K-1)//K*K; h=(im.height+K-1)//K*K
    c=Image.new('L',(w,h),0); c.paste(im,(0,0))
    tw=min(w//K, 100)   # (the box is 104 wide: a long name narrowed to fit, as the game's own long ones)
    return c.resize((tw,h//K), Image.BOX if tw==w//K else Image.LANCZOS)
out=[]
for name in ('DURAL','MUE','KOJAC'):
    im=render(name); im.save(name+'.png')
    rows=[''.join('%x'%min(15,(im.getpixel((x,y))+8)//17) for x in range(im.width)) for y in range(im.height)]
    out.append((name,im.width,im.height,rows))
with open('select_names.inc','w') as f:
    f.write('// The select\'s names for the Secret characters (hud_names.cpp\'s draw_select_name): each a picture, a pixel\'s cover 0-f.\n// Made once from Liberation Sans Bold Italic (SIL Open Font License 1.1) at a %d pixel cap height, a long one narrowed to 100 pixels; not made at build.\n'%CAP)
    for name,w,h,rows in out:
        f.write('{ "%s", %d, %d, {\n'%(name,w,h)); f.write(''.join('\t"%s",\n'%r for r in rows)); f.write('} },\n')
print([(n,w,h) for n,w,h,_ in out])
