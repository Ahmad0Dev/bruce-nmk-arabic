import sys
from PIL import Image, ImageDraw, ImageFont
import os
FONT=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','fonts','IBMPlexSansArabic-Medium.ttf'); LINE_H=int(sys.argv[2]) if len(sys.argv)>2 else 18
S=int(sys.argv[1]) if len(sys.argv)>1 else 15
NAME=sys.argv[3]
f=ImageFont.truetype(FONT,S,layout_engine=ImageFont.Layout.BASIC)
cps=list(range(0x20,0x7F))+[0x060C,0x061B,0x061F,0x0640]+list(range(0x0660,0x066A))+list(range(0xFE80,0xFEFD))+[0x2026,0x2022,0x2190,0x2192,0x2194,0x2191,0x2193]
glyphs=[];top=0;bot=0
for cp in cps:
    ch=chr(cp)
    if cp in (0xFE73,0xFE75): continue
    adv=round(f.getlength(ch))
    im=Image.new('L',(S*4,S*4),0); d=ImageDraw.Draw(im); ox=S; base=S*2
    d.text((ox,base),ch,font=f,fill=255,anchor='ls')
    bb=im.getbbox()
    if bb is None: glyphs.append((cp,adv,0,0,0,0,b'')); continue
    x0,y0,x1,y1=bb; w=x1-x0;h=y1-y0
    px=im.crop(bb).load(); vals=[]
    for y in range(h):
        for x in range(w): vals.append(px[x,y]>>4)
    # RLE nibbles: value 1..15 = one pixel; 0 then n = n+1 empty pixels
    data=[]; i=0
    while i<len(vals):
        if vals[i]: data.append(vals[i]); i+=1
        else:
            r=0
            while i<len(vals) and vals[i]==0 and r<16: r+=1; i+=1
            data+= [0, r-1]
    if len(data)%2: data.append(0)
    packed=bytes((data[i]<<4)|data[i+1] for i in range(0,len(data),2))
    glyphs.append((cp,adv,x0-ox,y0-base,w,h,packed))
    top=min(top,y0-base);bot=max(bot,y1-base)
print('size',S,'ascent',-top,'descent',bot,'total',bot-top,file=sys.stderr)
asc=-top
# center vertically within LINE_H
BASE=asc+max(0,(LINE_H-(bot-top))//2)
out=['// Auto-generated from IBM Plex Sans Arabic Medium (SIL OFL 1.1). Do not edit. Bitmaps are RLE 4-bit (see arRender).']
blob=bytearray(); tbl=[]
for cp,adv,xo,yo,w,h,p in sorted(glyphs):
    tbl.append(f'{{0x{cp:04X},{len(blob)},{adv},{xo},{yo},{w},{h}}}'); blob+=p
out.append('static const uint8_t AR_BMP_'+NAME+'[] = {'+','.join(str(b) for b in blob)+'};')
out.append('static const ArGlyph AR_GL_'+NAME+'[] = {'+',\n'.join(tbl)+'};')
out.append(f'static const ArFont AR_FONT_{NAME} = {{AR_GL_{NAME}, AR_BMP_{NAME}, {len(tbl)}, {LINE_H}, {BASE}}};')
open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','src','core','arabic_font_'+NAME+'.inc'),'w').write('\n'.join(out)+'\n')
print(len(tbl),'glyphs',len(blob),'bytes',file=sys.stderr)
