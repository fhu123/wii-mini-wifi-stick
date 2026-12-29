# Macht aus einem Bild ein WiiFlow-Design.  Aufruf: design_bauen.py ZIEL Name Bild [Name Bild ...]
import os,sys,re
from PIL import Image,ImageOps,ImageStat
def bauen(ziel,name,bild):
    im=ImageOps.exif_transpose(Image.open(bild)).convert('RGB')
    if im.size!=(640,480): im=ImageOps.fit(im,(1708,960),Image.LANCZOS,centering=(.5,.35)).resize((640,480),Image.LANCZOS)  # 16:9, die Wii zieht es wieder breit
    os.makedirs(f'{ziel}/{name}',exist_ok=True); im.save(f'{ziel}/{name}/hintergrund.png')
    hell=ImageStat.Stat(im.convert('L').crop((160,360,480,480))).mean[0]>150
    schrift='#17131AFF' if hell else '#FFFFFFFF'
    with open(f'{ziel}/{name}.ini','w',newline='\n') as f: f.write(f'[GENERAL]\n\n[MAIN/BG]\ntexture=hintergrund.png\n\n[_COVERFLOW]\nfont_color={schrift}\n')
def sauber(n):
    for a,b in(('ä','ae'),('ö','oe'),('ü','ue'),('Ä','Ae'),('Ö','Oe'),('Ü','Ue'),('ß','ss')): n=n.replace(a,b)
    return re.sub(r'[^A-Za-z0-9 _-]','',n).strip()[:30] or 'Eigenes'
if __name__=='__main__':
    z,a=sys.argv[1],sys.argv[2:]
    if a and a[0]=='--bilder': a=[x for b in a[1:] for x in(sauber(os.path.splitext(os.path.basename(b))[0]),b)]
    for n,b in zip(a[::2],a[1::2]): bauen(z,n,b); print('Design fertig:',n)
