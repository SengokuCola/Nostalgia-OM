// E068 Picture Mode faces, in row-major palette indices. No rail or selection state.
// Slot 0 is transparent. The rail also uses black, white and gold at 1..3.
export const palette = [
  0x000000, 0x000000, 0xffffff, 0xffce4b, 0x17191b, 0xfff4d9, 0xe34b31, 0x196974,
  0x98545a, 0xbf7971, 0xd79474, 0xffc395, 0xf3d3b0, 0xf67d32, 0x4d9470, 0x1b3c54,
];
const BLACK=1, WHITE=2, GOLD=3, INK=4, PAPER=5, RED=6, TEAL=7;
const PEACH=12, ORANGE=13, GREEN=14, NAVY=15;
const weights={I:0,M:6,' ':1,'-':3,'&':6};

// Lay out the face in a 60-unit square. Round each edge so adjacent
// stripes meet even when this is drawn at a different resolution.
function face(size, base) {
  if (!Number.isSafeInteger(size) || size<=0) throw RangeError('Expected a positive integer side length');
  const pixels = new Uint8Array(size*size).fill(base);

  const px = n=>Math.round(n*size/60);
  function fill(x,y,w,h,c) {
    for(let row=y;row<y+h;row++) pixels.fill(c,row*size+x,row*size+x+w);
  }
  const box = (x,y,w,h,c)=>fill(px(x),px(y),px(x+w)-px(x),px(y+h)-px(y),c);

  // Hint the lettering on the destination grid. All letters on a line share
  // a stem weight, with room for the counters even on a 40px cover.
  function letter(a,x,y,w,h,c,t) {
    const u=Math.max(1,Math.min(t,Math.floor((h-2)/3)));
    const r=w-t, b=h-u, m=Math.floor(b/2), mid=Math.round(r/2);
    const rect=(l,top,q=w,z=h)=>fill(x+l,y+top,q-l,z-top,c);
    const bar=(j,l=0,q=w)=>rect(l,j,q,j+u);
    const stem=(i,top=0,z=h)=>rect(i,top,i+t,z);
    function slope(l,top,q,z) {
      let last=l;
      for(let j=top;j<z;j++) {
        const i=Math.round(l+(q-l)*(j-top)/Math.max(1,z-top-1));
        rect(Math.min(i,last+t),j,Math.max(i+t,last),j+1);
        last=i;
      }
    }
    function bowl(top,end,right=true) {
      const cut=Math.max(1,Math.round(t*.5));
      bar(top,cut,w-cut);bar(end-u,cut,w-cut);
      stem(0,top+cut,end-cut);
      if(right)stem(r,top+cut,end-cut);
    }
    switch(a) {
      case '&': {
        const rows=[56,108,108,56,51,110,102,59];
        for(let j=0;j<h;j++)for(let i=0;i<w;i++) {
          const bits=rows[Math.floor((j+.5)*8/h)];
          if(bits & (64>>Math.floor((i+.5)*7/w))) rect(i,j,i+1,j+1);
        }
        break;
      }
      case '-':bar(m);break;
      case '1':stem(mid);bar(b);slope(mid,0,0,m);break;
      case '2':bar(0,0,w-1);stem(r,1,m+1);bar(m);stem(0,m);bar(b);break;
      case '3':stem(r,1,h-1);bar(0,0,w-1);bar(m,1);bar(b,0,w-1);break;
      case '4': {
        const k=Math.round(r*.77),v=Math.round(b*.7);
        slope(k,0,0,v);stem(k);bar(v);break;
      }
      case '5':bar(0);stem(0,0,m);bar(m,0,w-1);stem(r,m+1,b);bar(b,0,w-1);break;
      case '6':bar(0,1);stem(0,1,b);bowl(m,h);break;
      case '7':bar(0);slope(r,u,0,h);break;
      case '8':bowl(0,m+u);bowl(m,h);break;
      case '9':bowl(0,m+u);stem(r,m,b);bar(b,0,w-1);break;
      case 'A':
        slope(mid-1,0,0,m);slope(mid,0,r,m);
        stem(0,m);stem(r,m);bar(m+1);break;
      case 'B':
        stem(0);bowl(0,m+u);bowl(m,h);break;
      case 'C': {
        const tip=Math.max(u+1,Math.round(h/3)),cut=Math.max(1,Math.round(t*.5));
        bowl(0,h,false);stem(r,cut,tip);stem(r,h-tip,h-cut);
        break;
      }
      case 'D':stem(0);bowl(0,h);break;
      case 'E':stem(0);bar(0);bar(m,0,w-1);bar(b);break;
      case 'F':stem(0);bar(0);bar(m,0,w-1);break;
      case 'G':bowl(0,h,false);bar(m,Math.floor(w/2));stem(r,m,h-1);break;
      case 'H':stem(0);stem(r);bar(m);break;
      case 'I':rect(0,0);break;
      case 'J':stem(r,0,h-1);stem(0,b-u,h-1);bar(b,1,w-1);break;
      case 'K':stem(0);slope(r,0,0,m+u);slope(mid,m,r,h);break;
      case 'L':stem(0);bar(b);break;
      case 'M':
        stem(0);stem(r);slope(0,0,mid,m+u+1);slope(r,0,mid,m+u+1);break;
      case 'N':stem(0);stem(r);slope(0,0,r,h);break;
      case 'O':case '0':bowl(0,h);break;
      case 'P':case 'R':
        stem(0);bowl(0,m+u);
        if(a==='R')slope(mid,m,r,h);
        break;
      case 'Q':bowl(0,h);slope(mid,m+1,r,h);break;
      case 'S':
        bar(0,1);stem(0,1,m);bar(m,1,w-1);stem(r,m+1,b);bar(b,0,w-1);break;
      case 'T':bar(0);stem(mid);break;
      case 'U':stem(0,0,h-1);stem(r,0,h-1);bar(b,1,w-1);break;
      case 'V':slope(0,0,mid,h);slope(r,0,mid,h);break;
      case 'W':
        slope(0,0,Math.floor(mid*.5),h);slope(r,0,Math.ceil(mid*1.5),h);
        slope(mid,m,Math.floor(mid*.5),h);slope(mid,m,Math.ceil(mid*1.5),h);break;
      case 'X':slope(0,0,r,h);slope(r,0,0,h);break;
      case 'Y':slope(0,0,mid,m+1);slope(r,0,mid,m+1);stem(mid,m);break;
      case 'Z':bar(0);slope(r,0,0,h);bar(b);break;
    }
  }

  function line(s,x,y,w,h,c=INK) {
    const height=px(h),width=px(w),top=px(y),left=x===null?Math.floor((size-width)/2):px(x);
    const gap=Math.max(1,Math.round(width/s.length*.15));
    const t=Math.max(1,Math.min(Math.floor((height+2)/5),Math.floor(width/(s.length*3))));
    // I takes exactly one stem. Distribute the remaining width by letter.
    const widths=Array.from(s,a=>weights[a]??5);
    const span=width-(s.length-1)*gap-widths.filter(n=>n===0).length*t;
    const total=widths.reduce((sum,v)=>sum+v,0);
    let end=0,pad=total?0:Math.floor(span/2);
    for(let i=0;i<s.length;i++) {
      const a=left+i*gap+pad+Math.round(span*end/(total||1));
      if(s[i]==='I')pad+=t;
      end+=widths[i];
      if(s[i]===' ')continue;
      const b=left+i*gap+pad+Math.round(span*end/(total||1));
      letter(s[i],a,top,b-a,height,c,t);
    }
  }
  return {pixels,box,line};
}

function checkIndex(index) {
  if (!Number.isInteger(index) || index<0 || index>=6)
    throw RangeError('Expected a cover index from 0 to 5');
}

// For thumbnails below the lettering grid, sample the centres of the source pixels.
function thumbnail(source,size) {
  const dest=new Uint8Array(size*size);
  const sample=v=>Math.floor((v+.5)*40/size);
  for(let y=0;y<size;y++)for(let x=0;x<size;x++)dest[y*size+x]=source[sample(y)*40+sample(x)];
  return dest;
}

export function cover(index,size=60) {
  checkIndex(index);
  if (Number.isInteger(size) && size>0 && size<40) return thumbnail(cover(index,40),size);
  const {pixels,box,line}=face(size,[PAPER,PEACH,TEAL,PAPER,GOLD,NAVY][index]);
  switch(index) {
    case 0:
      box(0,0,60,20,INK);
      box(5,4,12,12,RED);
      line('MONO',23,6,32,8,PAPER);
      line('LEICA',5,24,50,13);
      line('M',5,41,16,14);
      box(27,45,29,7,INK);
      break;
    case 1:
      for(let i=0;i<4;i++) box(0,3+4*i,60,3,8+i);
      line('PRO',4,22,40,14);
      line('MIST',4,40,50,14);
      break;
    case 2:
      box(0,0,60,27,ORANGE);
      box(0,27,60,3,PAPER);
      line('ORANGE',null,10,54,10);
      line('& TEAL',null,37,53,12,PAPER);
      break;
    case 3:
      [RED,ORANGE,GOLD,GREEN,TEAL].forEach((c,i)=>box(0,3+3*i,60,3,c));
      line('EVERY',4,24,52,12);
      line('THING',4,40,52,12);
      break;
    case 4:
      box(0,0,60,5,RED);
      box(0,27,60,28,INK);
      line('TRI-X',null,10,48,13);
      line('400',null,33,42,17,PAPER);
      break;
    case 5:
      box(0,0,60,5,RED);
      box(0,5,60,3,GOLD);
      box(0,9,60,2,PAPER);
      line('CINE',null,17,43,13,PAPER);
      line('800',null,35,44,17,GOLD);
      break;
  }
  return pixels;
}

// OM-3 style film tag for rolls without an 80px reference, plus the unnamed ART fallback.
// Palette roles: 0 = body, 1 = paper/text, 2 = diagonal accent, 3 = header ink.
export function rollTile(top,bottom,{headerInk=3}={}) {
  const {pixels,box,line}=face(48,0);
  // Light paper top band matching OM-3's 39/144 header proportion.
  box(0,0,60,16,1);
  line(top,3,3,Math.min(top.length*9,52),10,headerInk);
  // Diagonal accent ribbon matching OM-3's (0,104)->(143,69) stripe.
  for (let x=0;x<48;x++) {
    const ry=Math.round(35-x*12/47);
    for (let y=ry;y<Math.min(48,ry+7);y++) {
      if (y>=13) pixels[y*48+x]=2;
    }
  }
  // Left-aligned speed/model name and subtle 135/36 footer mark.
  line(bottom,3,19,Math.min(bottom.length*13,52),14,1);
  line('135',3,50,15,6,1);
  box(21,52,2,2,1);
  line('36',26,50,10,6,1);
  return pixels;
}

// Vivid, renamed Natural, Muted, Portrait, Monotone and Custom.
export function standard(index,size=56,label='EP1 LAB') {
  checkIndex(index);
  if (Number.isInteger(size) && size>0 && size<40) return thumbnail(standard(index,40,label),size);
  const {pixels,box,line}=face(size,BLACK);
  box(2,4,56,52,WHITE);
  box(4,2,52,56,WHITE);
  if (index===1) {
    if (typeof label!=='string' || !/^[A-Z0-9 ]{1,7}$/.test(label) || !label.trim())
      throw RangeError('Expected 1 to 7 uppercase letters, digits or spaces');
    const text=label.trim().replace(/ +/g,' ');
    if (text.length<=3) line(text,null,15,Math.min(44,text.length*23),30,BLACK);
    else {
      const space=text.indexOf(' ',2);
      const split=space>=2 && space<=4 ? space : Math.ceil(text.length/2);
      const top=text.slice(0,split).trim(), bottom=text.slice(split).trim();
      const width=n=>Math.min(46,16*n);
      box(6,6,48,23,BLACK);
      line(top,null,10,Math.min(42,width(top.length)),15,WHITE);
      line(bottom,null,33,width(bottom.length),17,BLACK);
    }
  } else if (index===2) {
    // Open jaw and ring handle, at 45 degrees like the setting icon.
    for (let y=0;y<size;y++) for (let x=0;x<size;x++) {
      const a=60*(x+.5)/size-30, b=60*(y+.5)/size-21;
      const u=(a+b)*Math.SQRT1_2, v=(a-b)*Math.SQRT1_2;
      const jaw=(u+9)**2+v*v<=66 && !(u < -8 && Math.abs(v)<4);
      const ring=(u-12)**2+v*v;
      if (jaw || (u>=-7 && u<=10 && Math.abs(v)<3.5) || (ring<=32 && ring>=5))
        pixels[y*size+x]=BLACK;
    }
    line('MUTED',null,39,48,12,BLACK);
  } else {
    const initial=['V','','','P','M','C'][index];
    line(initial,null,12,initial==='M'?34:28,36,BLACK);
  }
  return pixels;
}
