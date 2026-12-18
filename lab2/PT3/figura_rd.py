"""Desenha as curvas taxa-distorção médias do exercício 7 (figura rd_lossy.pdf do relatório).

Lê resultados/lossy.csv (gerado por bench_lossy.py) e escreve o PDF diretamente, sem matplotlib.
Uso: python3 figura_rd.py [resultados/lossy.csv] [../PT4/figs/rd_lossy.pdf]
"""
import csv, math, statistics, sys
AQUI=__import__("os").path.dirname(__import__("os").path.abspath(__file__))
entrada=sys.argv[1] if len(sys.argv)>1 else AQUI+"/resultados/lossy.csv"
out=sys.argv[2] if len(sys.argv)>2 else AQUI+"/../PT4/figs/rd_lossy.pdf"
rows=list(csv.DictReader(open(entrada)))
codecs=[("nosso","nosso",(0.75,0.22,0.17),1.8),("jpeg2000","JPEG 2000",(0.14,0.34,0.65),1.2),("webp","WebP",(0.12,0.52,0.29),1.2),("jpeg","JPEG",(0.55,0.55,0.55),1.2)]
def interp(p,t):
    p=sorted(x for x in p if x[1]<99)
    for (b0,s0),(b1,s1) in zip(p,p[1:]):
        if b0<=t<=b1 and b1>b0: return s0+(s1-s0)*(math.log(t)-math.log(b0))/(math.log(b1)-math.log(b0))
def curva(conj,c):
    r=[x for x in rows if x['conjunto']==conj and x['codec']==c]; imgs=sorted({x['imagem'] for x in r})
    pts={i:[(float(x['bpp']),float(x['psnr'])) for x in r if x['imagem']==i] for i in imgs}
    lo=max(min(b for b,_ in v) for v in pts.values())*1.000001; hi=min(max(b for b,s in v if s<99) for v in pts.values())*0.999999
    xs=[math.exp(math.log(lo)+(math.log(hi)-math.log(lo))*k/80) for k in range(81)]
    return [(t,statistics.mean(interp(pts[i],t) for i in imgs)) for t in xs]
W,H=600,215; ops=[]
def esc(t): return t.replace('\\','\\\\').replace('(','\\(').replace(')','\\)').encode('latin-1')
def line(x1,y1,x2,y2,cor=(0,0,0),w=0.5): ops.append(b'%.3f %.3f %.3f RG %.2f w %.2f %.2f m %.2f %.2f l S'%(*cor,w,x1,H-y1,x2,H-y2))
def poly(pts,cor,w): ops.append(b'%.3f %.3f %.3f RG %.2f w 1 j '%(*cor,w)+b' '.join(b'%.2f %.2f %s'%(x,H-y,b'm' if i==0 else b'l') for i,(x,y) in enumerate(pts))+b' S')
def text(x,y,t,size=7,align='l',rot=False):
    wdt=0.5*size*len(t); dx={'l':0,'c':-wdt/2,'r':-wdt}[align]
    if rot: ops.append(b'BT /F1 %d Tf 0 1 -1 0 %.2f %.2f Tm (%s) Tj ET'%(size,x,H-y+dx,esc(t)))
    else: ops.append(b'BT /F1 %d Tf %.2f %.2f Td (%s) Tj ET'%(size,x+dx,H-y,esc(t)))
pw,ph=235,150
for k,(conj,tit,ticks) in enumerate([("PGM","7 imagens PGM (8 bits)",[0.1,0.25,0.5,1,2]),("PPM","12 imagens PPM (RGB, 8 bits)",[0.25,0.5,1,2,4,6])]):
    cs={c:curva(conj,c) for c,_,_,_ in codecs}; allp=[p for v in cs.values() for p in v]
    x0=48+k*300; y0=18; bx=(math.log(min(ticks)),math.log(max(ticks)))
    ymin=5*math.floor(min(s for _,s in allp)/5); ymax=5*math.ceil(max(s for _,s in allp)/5)
    X=lambda b:x0+(math.log(b)-bx[0])/(bx[1]-bx[0])*pw; Y=lambda s:y0+ph-(s-ymin)/(ymax-ymin)*ph
    text(x0+pw/2,y0-6,tit,8,'c')
    for yv in range(int(ymin),int(ymax)+1,5): line(x0,Y(yv),x0+pw,Y(yv),(0.88,0.88,0.88),0.4); text(x0-4,Y(yv)+2.5,str(yv),7,'r')
    for t in ticks: line(X(t),y0,X(t),y0+ph,(0.88,0.88,0.88),0.4); text(X(t),y0+ph+10,str(t).replace('.',','),7,'c')
    for a,b,c,d in((x0,y0,x0+pw,y0),(x0,y0+ph,x0+pw,y0+ph),(x0,y0,x0,y0+ph),(x0+pw,y0,x0+pw,y0+ph)): line(a,b,c,d,(0.3,0.3,0.3),0.6)
    text(x0+pw/2,y0+ph+22,'bits por píxel',7,'c'); text(x0-24,y0+ph/2,'PSNR médio (dB)',7,'c',rot=True)
    for c,nome,cor,lw in codecs: poly([(X(b),Y(s)) for b,s in cs[c] if bx[0]<=math.log(b)<=bx[1]],cor,lw)
    for j,(c,nome,cor,lw) in enumerate(codecs):
        yy=y0+9+j*9; line(x0+6,yy,x0+22,yy,cor,lw); text(x0+26,yy+2.5,nome,7)
content=b'\n'.join(ops)
objs=[b'<< /Type /Catalog /Pages 2 0 R >>',b'<< /Type /Pages /Kids [3 0 R] /Count 1 >>',
 b'<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %d %d] /Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>'%(W,H),
 b'<< /Length %d >>\nstream\n'%len(content)+content+b'\nendstream',
 b'<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>']
pdf=b'%PDF-1.4\n'; offs=[]
for i,o in enumerate(objs): offs.append(len(pdf)); pdf+=b'%d 0 obj\n'%(i+1)+o+b'\nendobj\n'
x=len(pdf); pdf+=b'xref\n0 %d\n0000000000 65535 f \n'%(len(objs)+1)+b''.join(b'%010d 00000 n \n'%o for o in offs)
pdf+=b'trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n'%(len(objs)+1,x); open(out,'wb').write(pdf)
