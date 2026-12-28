"""Rebuild the Cove native icons from the editable artwork; Python/Pillow and Inkscape required."""
from pathlib import Path
from PIL import Image
import argparse, struct, io, subprocess, tempfile
BASE=Path(__file__).resolve().parent
RES=BASE.parents[2]/'res'
SIZES=(16,20,24,32,40,48,64,128,256)
def render(svg,n):
    with tempfile.TemporaryDirectory() as d:
        png=Path(d)/'icon.png'
        subprocess.run(['inkscape',str(svg),'--export-type=png',f'--export-filename={png}','-w',str(n),'-h',str(n)],check=True)
        return Image.open(png).convert('RGBA')
def pack(img,box):
    img=img.crop(box);img.thumbnail((944,944),Image.Resampling.LANCZOS)
    result=Image.new('RGBA',(1024,1024));result.alpha_composite(img,((1024-img.width)//2,(1024-img.height)//2))
    return result
def ico(path,frames):
    chunks=[];offset=6+16*len(frames)
    for n,img in frames:
        f=io.BytesIO();img.convert('RGBA').save(f,format='PNG',optimize=True)
        data=f.getvalue();w=n%256
        chunks.append((struct.pack('<BBBBHHII',w,w,0,0,1,32,len(data),offset),data));offset+=len(data)
    path.write_bytes(struct.pack('<HHH',0,1,len(chunks))+b''.join(x[0] for x in chunks)+b''.join(x[1] for x in chunks))
def main():
    ap=argparse.ArgumentParser();ap.add_argument('--output',type=Path,required=True)
    out=ap.parse_args().output;out.mkdir(parents=True,exist_ok=True)
    a=Image.open(BASE/'cove-icon-master.png').convert('RGBA')
    b=Image.open(BASE/'cove-icon-light-master.png').convert('RGBA')
    alpha=a.getchannel('A');box=alpha.point(lambda x:255 if x>=32 else 0).getbbox();b.putalpha(alpha)
    for mode,img,svg,target in [('dark',pack(a,box),'cove-small.svg','app.ico'),('light',pack(b,box),'cove-small-light.svg','app-white.ico')]:
        ico(out/target,[(n,render(BASE/svg,n) if n<=32 else img.resize((n,n),Image.Resampling.LANCZOS)) for n in SIZES])
        ico(out/f'tray-{mode}.ico',[(n,render(RES/f'tray-{mode}.svg',n)) for n in SIZES])
if __name__=='__main__':main()
