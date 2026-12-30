/* Astra PE32 runtime. Only for the two local, known images. */
#include <stdio.h>
extern int open(const char*,int,...),close(int),strcmp(const char*,const char*);
extern long read(int,void*,long),syscall(long,...);
extern void *malloc(unsigned long),*memcpy(void*,const void*,unsigned long);
typedef unsigned char B;
typedef unsigned int U;
#define SIZE 0x10000000
#define GATE 0x100000
#define TE 0x20000
#define D3 0x50000
#define DEV 0x52000
#define M(x) (*(U*)(ram+(x)))
static B *ram;
static U regs[10],base,hp=0x2000000,ntls,steps;
#define err M(TE+52)
#define tls ((U*)(ram+0x21000))
static char *names[2048];
static U gates;
static U frames,now,keycode,windowProc,lastframe,held,until,drawframe=1;
static U releaseAt,scan;
static U keyscan(U k){
switch(k){
case 13:return 28;case 27:return 1;case 38:return 0x148;case 40:return 0x150;
case 37:return 0x14b;case 39:return 0x14d;case 32:return 57;
case 'A':return 30;case 'D':return 32;case 'S':return 31;case 'W':return 17;
case 'E':return 18;case 'F':return 33;case 'R':return 19;case 'C':return 46;
case 'V':return 47;case 'H':return 35;case 'X':return 45;
default:return k>='1'&&k<='9'?k-'1'+2:0;
}
}
static U vk(long key){
if(key==10)return 13;

if(key==256)return 38;if(key==512)return 40;if(key==768)return 39;if(key==1024)return 37;
if(key>0&&key<=255)return key>=97&&key<=122?key-32:key;
return 0;
}
static U rgb[450*800],fvf,scene,width=800,height=450;
static U pixels[1024*768];
static char method[120][16];
static void presentPixels(void){
for(U y=0;y<450;y++)for(U x=0;x<800;x++)rgb[y*800+x]=pixels[(y*height/450)*width+x*width/800];
syscall(600L,rgb);
}
static int ok(U ptr,U len){return ptr<SIZE&&len<=SIZE-ptr;}
static U alloc(U n){
if(hp>=0xf800000-32||n>0xf800000-hp-32){printf("Allocation failed: %u at %x\n",n,hp);return 0;}
U p=hp;M(p)=n;hp+=(n+31)&~15U;return p+16;
}
static U bins[17409];
static U binof(U n){return n<=16384?(n+15)/16:1024+((n+4095)>>12);}
static U heapalloc(U n){
if(n<=0x4000000){
U i=binof(n),p=bins[i];
if(p){
if(p<0x2000010||p>=hp||!ok(p,n)||M(p-8)!=2)return 0;
bins[i]=M(p-12);M(p-16)=n;M(p-8)=1;
for(U j=0;j<n;j++)ram[p+j]=0;
return p;
}
}
U p=alloc(n>16384&&n<=0x4000000?(n+4095)&~4095U:n);if(p){M(p-16)=n;M(p-8)=1;}return p;
}
static U heapfree(U p){
if(p<0x2000010||p>=hp||M(p-8)!=1)return 0;
U n=M(p-16);M(p-8)=2;
if(n<=0x4000000){U i=binof(n);M(p-12)=bins[i];bins[i]=p;}
return 1;
}

static U gate(char *name){
if(!strcmp(name,"GetLastError"))return 0x110000;
if(!strcmp(name,"SetLastError"))return 0x110010;
if(!strcmp(name,"TlsGetValue"))return 0x110020;
for(U i=0;i<gates;i++)if(names[i]==name||!strcmp(names[i],name))return GATE+4*i;
if(gates>=2048)return 0;
U p=GATE+4*gates;M(p)=0x0b0f;names[gates++]=name;return p;
}
static int imports(U rva,int delay){
if(!rva)return 1;
U step=delay?32:20;
for(U e=base+rva;ok(e,step);e+=step){
U lib=M(e+(delay?4:12));if(!lib)return 1;
U off=delay&&!(M(e)&1)?0:base;
U src=M(e+(delay?16:0)),dst=M(e+(delay?12:16));
if(!src)src=dst;
for(U i=0;i<2048;i++){
U from=off+src+4*i,to=off+dst+4*i;
if(!ok(from,4)||!ok(to,4))return 0;
U n=M(from);if(!n)break;
char *name="ordinal";
if(n&0x80000000){
U ord=n&65535;
if(delay&&ord==11)name="DirectSoundCreate8";
if(!delay&&ord==115)name="WSAStartup";
if(!delay&&ord==116)name="WSACleanup";
if(!delay&&ord==111)name="WSAGetLastError";
if(!delay&&ord==23)name="socket";
if(!delay&&ord==3)name="closesocket";
if(!delay&&ord==6)name="DirectSoundCreate8";
}
if(!(n&0x80000000)){
U p=n+off+2;if(!ok(p,256))return 0;
U k=0;while(k<256&&ram[p+k])k++;if(k==256)return 0;
name=(char*)ram+p;
}
M(to)=gate(name);
}
}
return 0;
}
static U d(B *p){return *(U*)p;}
static U w(B *p){return *(unsigned short*)p;}
/* Local read-only adapter for the user's Astra-SA-AV DVD. */
static long dvd(int id, void *target, long size, long offset){
 static const long start[]={262599168,1202680320,1269428736,1419473408,1446441472,60118213,63535533,145173021};
 static const long length[]={940064768,66738176,150024192,26947584,270096384,3417320,80830513,14383616};
 if(id<0||id>=8||size<0||offset<0||offset>length[id])return -1;
 if(size>length[id]-offset)size=length[id]-offset;
 long done=0;
 while(done<size){
  long n=size-done;if(n>524288)n=524288;
  if(syscall(609L,(char*)target+done,n,start[id]+offset+done,1879093248L)!=n)return -1;
  done+=n;
 }
 return done;
}
static int discCheck(void){
 unsigned char h[8];
 for(int i=0;i<8;i++){
  if(dvd(i,h,8,0)!=8){
   puts("Missing SA DVD. Attach Astra-SA-AV.iso as DVD 2 and reboot.");
   return 1;
  }
  if((i<5&&d(h)!=0x32524556)||(i==5&&d(h)!=0x69647561)||(i==6&&d(h)!=373)||(i==7&&w(h)!=0x5a4d)){
   printf("Unexpected data on SA DVD, resource %d\n",i);
   return 1;
  }
 }
 puts("SA DVD ready: PE32, world, sound banks, 5 IMG archives.");
 return 0;
}
static int load(char *path){

B *raw=malloc(16<<20);ram=malloc(SIZE);
if(!raw||!ram)return 0;
long n=dvd(7,raw,16<<20,0);
if(n<256||w(raw)!=0x5a4d||d(raw+60)>n-248)return 0;
B *pe=raw+d(raw+60),*op=pe+24,*sh=op+w(pe+20);
if(d(pe)!=0x4550||w(pe+4)!=332||w(op)!=267||w(pe+20)<224)return 0;
base=d(op+28);U size=d(op+56),h=d(op+60);
if(base!=0x400000||size>0x1c00000||h>size||h>n||d(op+16)>=size)return 0;
if(w(pe+6)>96||sh+40*w(pe+6)>raw+n)return 0;
memcpy(ram+base,raw,h);
for(U i=0;i<w(pe+6);i++,sh+=40){
U len=d(sh+16),dst=d(sh+12),src=d(sh+20);
if(dst>size||len>size-dst||src>n||len>n-src)return 0;
memcpy(ram+base+dst,raw+src,len);
}
/* See tls.asm. */
static B fast[]={161,52,0,2,0,195,144,144,144,144,144,144,144,144,144,144,139,68,36,4,163,52,0,2,0,49,192,194,4,0,144,144,139,68,36,4,61,128,0,0,0,115,20,139,4,133,0,16,2,0,199,5,52,0,2,0,0,0,0,0,194,4,0,199,5,52,0,2,0,87,0,0,0,49,192,194,4,0};memcpy(ram+0x110000,fast,sizeof(fast));
if(!imports(d(op+104),0)||!imports(d(op+200),1))return 0;
regs[8]=base+d(op+16);regs[4]=SIZE-0x1004;
M(regs[4])=gate("return");M(TE)=~0U;M(TE+4)=SIZE;M(TE+8)=0xf800000;
M(TE+24)=TE;M(TE+48)=0x30000;M(0x30008)=base;
memcpy(ram+0x40000,path,path[0]==100?7:11);
printf("%s  PE32   entry %x   %u import gates\n",path,regs[8],gates-1);
return 1;
}
static void triangle(float *a,float *b,float *c){
float ax=a[0],ay=a[1],bx=b[0]-ax,by=b[1]-ay,cx=c[0]-ax,cy=c[1]-ay;
float det=bx*cy-cx*by;if(det==0)return;
B *A=(B*)(a+4),*B1=(B*)(b+4),*C=(B*)(c+4);
for(int y=0;y<height;y++)for(int x=0;x<width;x++){
float u=((x-ax)*cy-(y-ay)*cx)/det,v=((y-ay)*bx-(x-ax)*by)/det,w=1-u-v;
if(u<0||v<0||w<0)continue;
U col=0;for(int j=0;j<3;j++)col|=((U)(w*A[j]+u*B1[j]+v*C[j]))<<(8*j);
pixels[y*width+x]=col;
}
}
#define A(i) args[(i)+1]
#define IS(s) (!strcmp(name,s))
#define RET(v,n) do{regs[0]=(v);regs[8]=args[0];regs[4]+=4+4*(n);return 1;}while(0)
/* Cooperative scheduling at Win32 call boundaries. */
typedef struct {U r[10],teb[64],local[128],error,blocked,suspended,ended;} Thread;
static Thread tasks[8];
static U cur,count=1;
static int schedule(void){
U id=cur;
for(int k=0;k<count;k++){
id=(id+1)%count;
if(!tasks[id].suspended&&!tasks[id].blocked&&!tasks[id].ended)break;
}
if(tasks[id].suspended||tasks[id].blocked||tasks[id].ended){puts("No runnable threads");return 0;}
if(id==cur)return 1;
Thread *t=tasks+cur;
memcpy(t->r,regs,40);memcpy(t->local,tls,512);memcpy(t->teb,ram+TE,256);t->error=err;
t=tasks+id;cur=id;
memcpy(regs,t->r,40);memcpy(tls,t->local,512);memcpy(ram+TE,t->teb,256);err=t->error;
return 1;
}
static U sem[32],maxsem[32],ns;
static int threadapi(char *name,U *args){
if(IS("CreateThread")){
if(count>=8||!ok(A(2),1)||A(1)>0x400000)RET(0,6);
U len=A(1)>0x100000?A(1):0x100000,p=alloc(len);
if(!p)RET(0,6);
U id=count++,sp=p+len-72;Thread *t=tasks+id;
t->teb[0]=~0U;t->teb[1]=p+len;t->teb[2]=p;t->teb[6]=TE;t->teb[12]=0x30000;
M(sp)=gate("return");M(sp+4)=A(3);t->r[4]=sp;t->r[8]=A(2);
if(A(5)&&ok(A(5),4))M(A(5))=id+1;
t->suspended=(A(4)&4)!=0;
if(!frames)printf("Thread %u entry %x\n",id+1,A(2));
RET(200+id,6);
}
if(IS("GetCurrentThreadId"))RET(cur+1,0);
if(IS("GetThreadPriority"))RET(0,1);
if(IS("SetThreadPriority"))RET(1,2);
if(IS("ResumeThread")||IS("SuspendThread")||IS("TerminateThread")){
U id=A(0)-200;if(id>=count)RET(~0U,IS("TerminateThread")?2:1);
U s=tasks[id].suspended;
if(IS("TerminateThread")){tasks[id].ended=1;RET(1,2);}
if(IS("SuspendThread"))tasks[id].suspended++;else if(s)tasks[id].suspended--;
RET(s,1);
}
if(IS("return")&&cur){tasks[cur].ended=1;return 1;}
if(IS("CreateSemaphoreA")){
if(ns>=32||A(1)>A(2))RET(0,4);
sem[ns]=A(1);maxsem[ns]=A(2);ns++;RET(299+ns,4);
}
if(IS("ReleaseSemaphore")){
U i=A(0)-300;if(i>=ns||A(1)>maxsem[i]-sem[i])RET(0,3);
if(A(2)&&ok(A(2),4))M(A(2))=sem[i];
sem[i]+=A(1);
for(U j=0;j<count;j++)if(tasks[j].blocked==A(0))tasks[j].blocked=0;
RET(1,3);
}
if(IS("WaitForSingleObject")||IS("WaitForSingleObjectEx")){
U i=A(0)-300,n=IS("WaitForSingleObject")?2:3;
if(i<ns){
if(sem[i]){sem[i]--;RET(0,n);}
if(A(1)!=~0U)RET(258,n);
tasks[cur].blocked=A(0);return 1;
}
}
return -1;
}

/* Minimal software DirectDraw objects, one 32-bit display mode. */
#define DD 0x90000
#define SURF 0x91000
#define SLOT(o,i,n) M(M(o)+(i)*4)=gate(n)
static int same(char *p,char *q){
for(int i=0;i<64;i++){
int a=p[i],b=q[i];if(a>='A'&&a<='Z')a+=32;if(b>='A'&&b<='Z')b+=32;
if(a!=b)return 0;if(!a)return 1;
}return 0;
}
static U surface,displaymem;
static void desc(U p,U n){
for(U i=0;i<n;i++)ram[p+i]=0;
M(p)=n;M(p+4)=0x100e;M(p+8)=450;M(p+12)=800;M(p+16)=3200;
M(p+72)=32;M(p+76)=64;M(p+84)=32;
M(p+88)=0xff0000;M(p+92)=0xff00;M(p+96)=255;
}
typedef struct {int dx,dy,dz;B left,right,pad[2];} Mouse;
static Mouse mouse;
static int px=400,py=225,ptrstatus=-2;
static int clampd(int x){return x>120?120:x< -120?-120:x;}
static void pollmouse(void){
Mouse m;
mouse.dx=mouse.dy=mouse.dz=0;
if(ptrstatus==-1)return;
long r=syscall(606L,&m);
ptrstatus=r<0?-1:1;
if(r!=1)return;
mouse=m;
mouse.dx=clampd(m.dx);
mouse.dy=clampd(m.dy);
mouse.dz=clampd(m.dz)*120;
px+=mouse.dx;py+=mouse.dy;
if(px<0)px=0;if(px>=width)px=width-1;
if(py<0)py=0;if(py>=height)py=height-1;
}

static short stereo[16384];
static int audio=0;
static long output(U frames){
long n=syscall(607L,stereo,(long)frames);
audio=n==(long)frames?1:-1;return n;
}
static void click(void){
if(audio<0)return;
U noise=1519;
for(int i=0;i<2400;i++){
noise=noise*1664525+1013904223;
stereo[2*i]=stereo[2*i+1]=((int)(noise>>24)-128)*(2400-i)/128;
}
output(2400);
}
static void wave(U o,U f){
if(!ok(f,16)||!f)return;
U ch=*(unsigned short*)(ram+f+2);
if(*(unsigned short*)(ram+f)!=1||*(unsigned short*)(ram+f+14)!=16||ch<1||ch>2)return;
M(o+152)=ch;M(o+156)=M(f+4);
}
static U tick(void){return now+steps/512;}
static void advance(U o){
if(!ok(o,180)||!M(o+12)||!M(o+8))return;
U rate=M(o+156),ch=M(o+152);
if(rate<4000||rate>96000)rate=44100;
if(ch<1||ch>2)ch=2;
unsigned long long bytes=(unsigned long long)(tick()-M(o+160))*rate/1000*2*ch+M(o+164);
if(bytes>=M(o+8)&&!(M(o+12)&4)){M(o+12)=0;M(o+144)=0;}
else M(o+144)=bytes%M(o+8);
}

static void playclip(U o){
U size=M(o+8),p=M(o+4),off=M(o+144),ch=M(o+152),rate=M(o+156);
if(audio<0||!ok(p,size)||off>=size||ch<1||ch>2||rate<4000||rate>96000)return;
U count=(size-off)/(2*ch),i=0,nz=0;
short *src=(short*)(ram+p+off);
int gain=10000+(int)M(o+148);
for(;i<8192;i++){
U k=i*rate/48000;if(k>=count)break;
for(int j=0;j<2;j++){
int a=src[k*ch+(ch==1?0:j)]*gain/40000;
stereo[2*i+j]=a;if(a)nz=1;
}
}
static U last;if(i&&nz&&tick()-last>250){last=tick();output(i>2400?2400:i);}
}
static int avtest(void){
pollmouse();click();
printf("Astra AV: mouse API=%d AC97=%d (1=present -1=unavailable)\n",ptrstatus,audio);
puts("Move or click, Enter tests audio, Q exits");
for(;;){
pollmouse();long k=syscall(604L);
if(k==113||k==81)return 0;
if(k==13||k==10)click();
static int prev;
int buttons=mouse.left+2*mouse.right;
if((buttons&1)&&!(prev&1))click();
int changed=buttons!=prev;prev=buttons;
if(mouse.dx||mouse.dy||mouse.dz||changed)
printf("mouse %d %d wheel %d L%d R%d\n",px,py,mouse.dz,mouse.left,mouse.right);
for(volatile int j=0;j<100000;j++);
}
}

#define DS 0xe0000
static int soundapi(char *name,U *args){
if(IS("DirectSoundCreate8")&&ok(A(1),4)){
M(DS)=DS+16;M(A(1))=DS;
SLOT(DS,0,"Sound.Query");SLOT(DS,1,"AddRef");SLOT(DS,2,"Release");
SLOT(DS,3,"Sound.Create");SLOT(DS,4,"Sound.Caps");SLOT(DS,6,"Sound.Coop");
SLOT(DS,8,"Sound.Speakers");SLOT(DS,9,"Sound.SetSpeakers");SLOT(DS,11,"Sound.Cert");
if(!frames)puts("DirectSound 8: memory only (silent)");RET(0,3);
}
/* A clocked, silent PCM source for absent streams. cdecl, no music data. */
if(name[0]=='o'&&name[1]=='v'&&name[2]=='_'){
static U ids[32],cursor[32];
U i=0,limit=44100*120;
while(i<32&&ids[i]!=A(0))i++;
if(IS("ov_open_callbacks")||IS("ov_open")||IS("ov_test_callbacks")){
for(i=0;i<32&&ids[i]&&ids[i]!=A(1);i++);
if(i==32||!A(1))RET(-132,0);
ids[i]=A(1);cursor[i]=0;RET(0,0);
}
if(i>=32)RET(0,0);
if(IS("ov_clear")){ids[i]=0;RET(0,0);}
if(IS("ov_info")){U p=0x120000+64*i;M(p+4)=2;M(p+8)=44100;RET(p,0);}
if(IS("ov_time_tell")||IS("ov_time_total")){
/* cdecl returns a double in ST(0). Per-thread fld qword [p+8], ret. */
U p=0x122000+cur*16;
ram[p]=0xdd;ram[p+1]=5;M(p+2)=p+8;ram[p+6]=0xc3;
*(double*)(ram+p+8)=IS("ov_time_total")?120.0:cursor[i]/44100.0;
regs[8]=p;return 1;
}
if(IS("ov_comment"))RET(0x121000,0);
if(IS("ov_read")){
U n=A(2)&~3U;if(n>(limit-cursor[i])*4)n=(limit-cursor[i])*4;
if(!ok(A(1),n)||n>1048576)RET(-131,0);
for(U q=0;q<n;q+=4)M(A(1)+q)=0;
if(A(6)&&ok(A(6),4))M(A(6))=0;
cursor[i]+=n/4;RET(n,0);
}
if(IS("ov_pcm_seek")||IS("ov_pcm_seek_page")){
if(A(3)||A(2)>limit)RET(-131,0);
cursor[i]=A(2);RET(0,0);
}
if(IS("ov_time_seek")){double t;memcpy(&t,args+2,8);if(!(t>=0&&t<=120))RET(-131,0);cursor[i]=(U)(44100*t);RET(0,0);}
if(IS("ov_pcm_total")||IS("ov_pcm_tell")){regs[2]=0;RET(IS("ov_pcm_total")?limit:cursor[i],0);}
}


if(IS("Sound.Coop"))RET(0,3);
if(IS("Sound.Speakers")&&ok(A(1),4)){M(A(1))=4;RET(0,2);}
if(IS("Sound.SetSpeakers"))RET(0,2);
if(IS("Sound.Cert")&&ok(A(1),4)){M(A(1))=1;RET(0,2);}
if(IS("Sound.Caps")&&ok(A(1),96)){
U p=A(1);for(U j=0;j<96;j+=4)M(p+j)=0;
M(p)=96;M(p+4)=0xf0f;M(p+8)=100;M(p+12)=200000;M(p+16)=1;for(int j=20;j<68;j+=4)M(p+j)=32;M(p+68)=M(p+72)=M(p+76)=0x1000000;RET(0,2);
}
if(IS("Buffer.Query")&&ok(A(1),16)&&ok(A(2),4)){
U id=M(A(1));
if(id==0x31efac30){U o=0xe1000;M(o)=o+16;M(A(2))=o;SLOT(o,1,"AddRef");SLOT(o,2,"Release");SLOT(o,3,"KS.Get");SLOT(o,4,"KS.Set");SLOT(o,5,"KS.Query");RET(0,3);}
if(id==0x279afa85||id==0x6825a449){M(A(2))=A(0);RET(0,3);}
if(id==0x279afa84||id==0x279afa86){
U o=alloc(256);if(!o)RET(0x8007000e,3);
M(o)=o+16;M(A(2))=o;
SLOT(o,0,"Buffer.Query");SLOT(o,1,"AddRef");SLOT(o,2,"Release");
SLOT(o,3,"Listener.Get");
if(id==0x279afa84){
SLOT(o,10,"Listener.Set");SLOT(o,11,"Listener.Value");SLOT(o,12,"Listener.Value");
SLOT(o,13,"Listener.Orientation");SLOT(o,14,"Listener.Vector");SLOT(o,15,"Listener.Value");
SLOT(o,16,"Listener.Vector");SLOT(o,17,"Listener.Commit");
}else{
SLOT(o,12,"Listener.Set");SLOT(o,13,"Listener.Angles");
for(int i=14;i<21;i++)SLOT(o,i,i==14||i>=19?"Listener.Vector":"Listener.Value");
}
RET(0,3);
}
}
if(IS("KS.Query")){if(ok(A(3),4))M(A(3))=0;RET(0x80070490,4);}
if(IS("KS.Get"))RET(0x80070490,8);
if(IS("KS.Set"))RET(0x80070490,7);
if(IS("Listener.Commit"))RET(0,1);
if(IS("Listener.Get")||IS("Listener.Set")){
U n=M(A(1));if(n>100||!ok(A(1),n))RET(0x80070057,IS("Listener.Get")?2:3);
if(IS("Listener.Get")){memcpy(ram+A(1),ram+A(0)+128,n);M(A(1))=n;RET(0,2);}
memcpy(ram+A(0)+128,ram+A(1),n);RET(0,3);
}
if(IS("Listener.Orientation"))RET(0,8);
if(IS("Listener.Vector"))RET(0,5);
if(IS("Listener.Angles"))RET(0,4);
if(IS("Listener.Value"))RET(0,3);

if(IS("Sound.Query")||IS("Buffer.Query")){
if(ok(A(2),4))M(A(2))=0;RET(0x80004002,3);
}
if(IS("Sound.Create")&&ok(A(1),20)&&ok(A(2),4)){
U size=M(A(1)+8);if(!size)size=65536;
U o=alloc(256),buf=alloc(size);
if(!o||!buf)RET(0x8007000e,4);
M(A(2))=o;M(o)=o+16;M(o+4)=buf;M(o+8)=size;
SLOT(o,0,"Buffer.Query");SLOT(o,1,"AddRef");SLOT(o,2,"Release");
wave(o,M(A(1)+16));SLOT(o,6,"Buffer.GetVolume");SLOT(o,4,"Buffer.Position");SLOT(o,9,"Buffer.Status");SLOT(o,11,"Buffer.Lock");
SLOT(o,12,"Buffer.Play");SLOT(o,13,"Buffer.Seek");SLOT(o,14,"Buffer.Format");
SLOT(o,15,"Buffer.SetVolume");SLOT(o,16,"Buffer.Value");SLOT(o,17,"Buffer.Value");
SLOT(o,18,"Buffer.Stop");SLOT(o,19,"Buffer.Unlock");SLOT(o,20,"Buffer.Restore");SLOT(o,21,"Buffer.FX");
RET(0,4);
}
if(IS("Buffer.GetVolume")){
if(!A(1)||!ok(A(1),4))RET(0x80070057,2);
M(A(1))=M(A(0)+148);RET(0,2);
}
if(IS("Buffer.SetVolume")){
if((int)A(1)>0||(int)A(1)<-10000)RET(0x80070057,2);
M(A(0)+148)=A(1);RET(0,2);
}
if(IS("Buffer.FX"))RET(A(1)?0x80004001:0,4);
if(IS("Buffer.Lock")&&ok(A(0),16)){
U o=A(0),size=M(o+8),p=M(o+4),start=A(1),n=A(2);
if(A(7)&2){start=0;n=size;}
if(start>=size||n>size||!ok(A(3),4)||!ok(A(4),4))RET(0x80070057,8);
U first=n>size-start?size-start:n;M(A(3))=p+start;M(A(4))=first;
if(A(5)&&ok(A(5),4))M(A(5))=n==first?0:p;
if(A(6)&&ok(A(6),4))M(A(6))=n-first;
RET(0,8);
}
if(IS("Buffer.Unlock"))RET(0,5);
if(IS("Buffer.Status")&&ok(A(1),4)){advance(A(0));M(A(1))=M(A(0)+12);RET(0,2);}
if(IS("Buffer.Position")){advance(A(0));
if(A(1)&&ok(A(1),4))M(A(1))=M(A(0)+144);
if(A(2)&&ok(A(2),4))M(A(2))=M(A(0)+144);RET(0,3);
}
if(IS("Buffer.Seek")){M(A(0)+160)=tick();M(A(0)+164)=M(A(0)+144)=A(1);RET(0,2);}
if(IS("Buffer.Play")){U o=A(0);M(o+160)=tick();M(o+164)=M(o+144);playclip(o);M(o+12)=1|((A(3)&1)?4:0);RET(0,4);}
if(IS("Buffer.Restore"))RET(0,1);
if(IS("Buffer.Stop")){M(A(0)+12)=0;RET(0,1);}
if(IS("Buffer.Format")){wave(A(0),A(1));RET(0,2);}
if(IS("Buffer.Value"))RET(0,2);
return -1;
}

/* D3D9 resources with system-memory backing */
static U colorbuf,depthbuf,activeRT,activeZ;
static U resource(U w,U h,U fmt,U bytes,int kind){
if(!bytes||bytes>0x3000000)return 0;
U o=heapalloc(160),p=heapalloc(bytes);if(!o||!p)return 0;M(o-4)=0x41565231;M(o+28)=1;
M(o)=o+32;M(o+4)=p;M(o+8)=bytes;M(o+12)=w;M(o+16)=h;M(o+20)=fmt;
SLOT(o,1,"AddRef");SLOT(o,2,"Release");SLOT(o,3,"ResDevice");SLOT(o,9,"PreLoad");SLOT(o,10,"ResourceType");M(o+24)=kind;
if(kind==1){SLOT(o,12,"SurfDesc");SLOT(o,13,"LockRect");SLOT(o,14,"UnlockRect");}
else if(kind==3){SLOT(o,13,"TexLevels");SLOT(o,17,"TexDesc");SLOT(o,18,"GetSurface");SLOT(o,19,"TexLock");SLOT(o,20,"TexUnlock");}
else {SLOT(o,11,"BufLock");SLOT(o,12,"BufUnlock");SLOT(o,13,"BufDesc");}
return o;
}
static U textures[16],stages[16][34],samplers[16][16],transforms[512][16],material[17],lights[16][26],enabled[16],streams[16][3],indices,decl,vs,ps;
#define DX1 0x31545844
#define DX3 0x33545844
#define DX5 0x35545844
static U pitchFor(U w,U fmt){
if(fmt==DX1)return ((w+3)/4)*8;
if(fmt==DX3||fmt==DX5)return ((w+3)/4)*16;
return w*(fmt==23||fmt==25||fmt==26?2:4);
}
static U expand565(U c){return 0xff000000|((c&63488)<<8)|((c&2016)<<5)|((c&31)<<3);}
static U blend(U a,U b,U t){
U m=0xff00ff;
U rb=(((a&m)*t+(b&m)*(256-t))>>8)&m;
return rb|((((a>>8&m)*t+(b>>8&m)*(256-t)))&0xff00ff00);
}
static U sample(U o,float u,float v){
if(!o||!ok(o,32))return ~0U;
U w=M(o+12),h=M(o+16),fmt=M(o+20),p=M(o+4);
if(!w||!h||w>4096||h>4096||!ok(p,M(o+8)))return ~0U;
U x=u<=0?0:u>=1?w-1:(U)(u*w),y=v<=0?0:v>=1?h-1:(U)(v*h);
if(fmt==DX1||fmt==DX3||fmt==DX5){
U q=p+y/4*pitchFor(w,fmt)+x/4*(fmt==DX1?8:16),j=(y&3)*4+(x&3);
U a=255;
if(fmt==DX3){a=((ram[q+j/2]>>(4*(j&1)))&15)*17;q+=8;}
if(fmt==DX5){
U l=ram[q],r=ram[q+1],k=(*(unsigned long long*)(ram+q)>>(16+j*3))&7;
a=k<2?(k?r:l):l>r?((8-k)*l+(k-1)*r)/7:k<6?((6-k)*l+(k-1)*r)/5:k==6?0:255;q+=8;
}
U f=M(q)&65535,g=M(q)>>16,i=(M(q+4)>>(j*2))&3;
U c=expand565(f),d=expand565(g);
if(i==3&&f<=g&&fmt==DX1)return 0;
U color=i==0?c:i==1?d:blend(c,d,f<=g&&fmt==DX1?128:i==2?171:85);
return (a<<24)|(color&0xffffff);
}
if(fmt==23)return expand565(M(p+2*(y*w+x))&65535);
if(fmt==25||fmt==26){U t=M(p+2*(y*w+x))&65535;
if(fmt==26)return ((t&15)|((t&240)<<4)|((t&3840)<<8)|((t&61440)<<12))*17;
return ((t&32768)?0xff000000:0)|((t&31744)<<9)|((t&992)<<6)|((t&31)<<3);
}
return M(p+4*(y*w+x))|(fmt==22?0xff000000:0);
}
static U states[256];
/* Fixed-function texture arguments for screen-space triangles. */
static U channel(U arg,U tex,U cur,U diffuse,U j){
U src=arg&15;
U value=src==0?diffuse:src==1?cur:src==2?tex:states[60];
U c=(value>>((arg&32)?24:8*j))&255;
return (arg&16)?255-c:c;
}
static U combine(U stage,U tex,U cur,U diffuse){
U out=0,*s=stages[stage];
for(U j=0;j<4;j++){
U k=j==3?4:1,op=s[k];
U a=channel(s[k+1],tex,cur,diffuse,j),b=channel(s[k+2],tex,cur,diffuse,j);
U f=states[60]>>24,c=cur>>(8*j)&255;
if(op==2)c=a;
else if(op==3)c=b;
else if(op==4)c=(a*b+127)/255;
else if(op==14)c=(a*f+b*(255-f)+127)/255;
else if(op==25)c=channel(s[j==3?27:26],tex,cur,diffuse,j)+(a*b+127)/255;
out|=(c>255?255:c)<<(8*j);
}
return out;
}

static float zbuffer[1024*768];
static int spatial;
static void matrix(float *v,U id){
float *m=(float*)transforms[id],q[4];
if(!m[0]&&!m[1]&&!m[2]&&!m[3])return;
for(U i=0;i<4;i++)q[i]=v[0]*m[i]+v[1]*m[i+4]+v[2]*m[i+8]+v[3]*m[i+12];
memcpy(v,q,16);
}
static int project3(float *v,float *src,U stride){
memcpy(v,src,12);v[3]=1;
*(U*)(v+4)=0xffffffff;v[5]=v[6]=0;
U count=M(decl+4);
for(U j=1;j<count&&j<64;j++){
U e=decl+64+8*j,off=M(e)>>16;
if((M(e)&65535)!=0)continue;
if(ram[e+6]==10&&ram[e+4]==4&&off+4<=stride)memcpy(v+4,(B*)src+off,4);
if(ram[e+6]==5&&!ram[e+7]&&off+8<=stride)memcpy(v+5,(B*)src+off,8);
}
matrix(v,256);matrix(v,2);matrix(v,3);
if(!(v[3]>.01f))return 0;
v[3]=1/v[3];v[0]=(1+v[0]*v[3])*width*.5f;v[1]=(1-v[1]*v[3])*height*.5f;v[2]*=v[3];
return v[0]>-5000&&v[0]<5000&&v[1]>-5000&&v[1]<5000;
}
static void raster(float *a,float *b,float *c,U stride){
float ax=a[0],ay=a[1],bx=b[0]-ax,by=b[1]-ay,cx=c[0]-ax,cy=c[1]-ay;
float det=bx*cy-cx*by;if(det==0)return;
int l=width,r=0,t=height,h=0;
for(int j=0;j<3;j++){
float *p=j==0?a:j==1?b:c;
if(p[0]<l)l=p[0];if(p[0]>r)r=p[0]+1;
if(p[1]<t)t=p[1];if(p[1]>h)h=p[1]+1;
}
if(l<0)l=0;if(t<0)t=0;if(r>width)r=width;if(h>height)h=height;
B *A0=(B*)(a+4),*B0=(B*)(b+4),*C0=(B*)(c+4);
for(int y=t;y<h;y++)for(int x=l;x<r;x++){
float u=((x-ax)*cy-(y-ay)*cx)/det,v=((y-ay)*bx-(x-ax)*by)/det,w=1-u-v;
if(u<-.00001||v<-.00001||w<-.00001)continue;
if(spatial){
U i=y*width+x;
float z=w*a[2]+u*b[2]+v*c[2];
if(states[7]&&(z<0||z>zbuffer[i]))continue;
if(states[14])zbuffer[i]=z;
float d=w*a[3]+u*b[3]+v*c[3];if(d<=0)continue;
w*=a[3]/d;u*=b[3]/d;v*=c[3]/d;
}
U col=~0U;
if(textures[0]&&stride>=28)col=sample(textures[0],w*a[5]+u*b[5]+v*c[5],w*a[6]+u*b[6]+v*c[6]);
U dst=0,diffuse=0;
for(int j=0;j<4;j++){
U light=(U)(w*A0[j]+u*B0[j]+v*C0[j]+.5f);
diffuse|=light<<(8*j);
dst|=(((col>>(8*j))&255)*light/255)<<(8*j);
}
if(stages[0][1]==14||stages[0][1]==25)dst=combine(0,col,diffuse,diffuse);
if(textures[1]&&stride>=28&&stages[1][1]>1){
U k=stride>=36&&stages[1][11]==1?7:5;
U tex=sample(textures[1],w*a[k]+u*b[k]+v*c[k],w*a[k+1]+u*b[k+1]+v*c[k+1]);
dst=combine(1,tex,dst,diffuse);
}
U i=y*width+x;
if(spatial){U c=0;
for(U q=0;q<24;q+=8){U k=((dst>>q)&255)*3/2+12;c|=(k>255?255:k)<<q;}
dst=c|(states[27]?dst&0xff000000:0xff000000);
}
if(states[27]&&states[20]==2){
U c=0;for(U q=0;q<24;q+=8){U k=((dst>>q)&255)+((pixels[i]>>q)&255);c|=(k>255?255:k)<<q;}pixels[i]=c;
}else pixels[i]=blend(dst,pixels[i],(dst>>24)+1);
}
}
static void submit(float *a,float *b,float *c,U stride){
spatial=decl&&ok(decl,576)&&ram[decl+68]==2&&ram[decl+70]==0;
if(!spatial){if(textures[0]&&ok(textures[0],160)&&M(textures[0]+128))return;if(stride>=20)raster(a,b,c,stride);return;}
float v[3][7];
if(project3(v[0],a,stride)&&project3(v[1],b,stride)&&project3(v[2],c,stride))raster(v[0],v[1],v[2],28);
}

static int primitive(char *name,U *args){
if(IS("Device.084")){
U t=A(1),n=A(4),ib=A(5),z=A(6)==102?4:2,vb=A(7),s=A(8);
if(!drawframe)RET(0,9);
if(t<4||t>6||s<12||s>256||n>8192||!ok(ib,z*(t==4?3*n:n+2)))RET(0x8876086c,9);
for(U i=0;i<n;i++){
float *v[3];
for(U j=0;j<3;j++){
U p=ib+z*(t==4?i*3+j:t==6&&!j?0:i+j);
U k=z==2?ram[p]+256*ram[p+1]:M(p);
if(k>SIZE/s||!ok(vb,(k+1)*s))RET(0x8876086c,9);
v[j]=(float*)(ram+vb+k*s);
}
submit(v[0],v[1],v[2],s);
}
RET(0,9);
}
if(IS("Device.082")){
if(!drawframe)RET(0,7);
U o=streams[0][0],s=streams[0][2],t=A(1),n=A(6);
if(!o||!indices||!ok(o,24)||!ok(indices,24)||s<12||s>256||t<4||t>6||n>8192)RET(0x8876086c,7);
U z=M(indices+20)==102?4:2,len=M(indices+8)/z;
U vb=M(o+4),ib=M(indices+4),off=streams[0][1],size=M(o+8);
if(!ok(vb,size)||!ok(ib,len*z)||off>size||A(5)>len||(t==4?n*3:n+2)>len-A(5))RET(0x8876086c,7);
for(U i=0;i<n;i++){
float *v[3];
for(U j=0;j<3;j++){
U k=A(5)+(t==4?3*i+j:t==6&&!j?0:i+j);
U p=ib+z*k,index=z==2?ram[p]+256*ram[p+1]:M(p);
U id=A(2)+index;
if(id>=(size-off)/s)RET(0x8876086c,7);
v[j]=(float*)(ram+vb+off+id*s);
}
submit(v[0],v[1],v[2],s);
}
RET(0,7);
}

if(!IS("Device.081"))return -1;
if(!drawframe)RET(0,4);
U o=streams[0][0],stride=streams[0][2],type=A(1),n=A(3);
if(!o||!ok(o,24)||stride<12||stride>256||type<4||type>6||n>8192){
printf("Unsupported primitive %u stride %u\n",type,stride);return 0;
}
U p=M(o+4)+streams[0][1]+A(2)*stride;
if(!ok(p,(type==4?3*n:n+2)*stride))return 0;
for(U j=0;j<n;j++){
U k=type==4?j*3:j;
submit((float*)(ram+p+(type==6?0:k)*stride),(float*)(ram+p+(k+1)*stride),(float*)(ram+p+(k+2)*stride),stride);
}
RET(0,4);
}

static int resourceapi(char *name,U *args){
if(IS("Device.034")){
U b[2][4],*ptr[2],pitch[2];
for(int j=0;j<2;j++){
U o=A(1+2*j),r=A(2+2*j);
if(!o||!ok(o,24)||(r&&!ok(r,16)))RET(0x8876086c,6);
U w=M(o+12),h=M(o+16),fmt=M(o+20);
if(!w||!h||w>4096||h>4096||(fmt!=21&&fmt!=22)||!ok(M(o+4),w*h*4)||M(o+8)<w*h*4)RET(0x8876086c,6);
pitch[j]=w;ptr[j]=o==colorbuf?pixels:(U*)(ram+M(o+4));
if(r)memcpy(b[j],ram+r,16);
else{b[j][0]=b[j][1]=0;b[j][2]=w;b[j][3]=h;}
if(b[j][2]>w||b[j][3]>h||b[j][2]<=b[j][0]||b[j][3]<=b[j][1])RET(0x8876086c,6);
b[j][2]-=b[j][0];b[j][3]-=b[j][1];
}
U *src=b[0],*dst=b[1];
if(A(1)==colorbuf&&ok(A(3),128)){
U owner=M(A(3)+124);if(owner&&ok(owner,160))M(owner+128)=1;
}
if(drawframe)for(U y=0;y<dst[3];y++){
U *a=ptr[0]+(src[1]+y*src[3]/dst[3])*pitch[0]+src[0];
U *d=ptr[1]+(dst[1]+y)*pitch[1]+dst[0];
for(U x=0;x<dst[2];x++)d[x]=a[x*src[2]/dst[2]];
}
RET(0,6);
}

if(IS("Decl.Get")&&ok(A(0),576)&&ok(A(2),4)){
U n=M(A(0)+4);
if(n>64)RET(0x8876086c,3);
if(A(1)){if(!ok(A(1),8*n))RET(0x8876086c,3);memcpy(ram+A(1),ram+A(0)+64,8*n);}
M(A(2))=n;RET(0,3);
}
if(IS("PreLoad"))RET(0,1);
if(IS("ResDevice")&&ok(A(1),4)){M(A(1))=DEV;RET(0,2);}
if(IS("ResourceType"))RET(M(A(0)+24),1);
if(IS("Device.038")||IS("Device.018")||IS("Device.040")){
int z=IS("Device.040");U n=z?2:IS("Device.018")?5:3,p=A(n-1);
if(!ok(p,4))RET(0x8876086c,n);
if(!colorbuf)activeRT=colorbuf=resource(width,height,21,width*height*4,1);
if(!depthbuf)activeZ=depthbuf=resource(width,height,75,width*height*4,1);
M(p)=z?activeZ:IS("Device.018")?colorbuf:activeRT;
RET(M(p)?0:0x88760866,n);
}
if(IS("Device.037")){activeRT=A(2);RET(0,3);}
if(IS("Device.039")){activeZ=A(1);RET(0,2);}
if(IS("SurfDesc")||IS("TexDesc")){
U o=A(0),n=IS("SurfDesc")?2:3,p=A(n-1);
if(!ok(p,32)||!ok(o,24))RET(0x8876086c,n);
M(p)=M(o+20);M(p+4)=1;M(p+8)=M(p+12)=M(p+16)=M(p+20)=0;
M(p+24)=M(o+12);M(p+28)=M(o+16);RET(0,n);
}
if(IS("Device.026")||IS("Device.027")){
if(!ok(A(5),4))RET(0x8876086c,7);
M(A(5))=resource(0,0,A(3),A(1),IS("Device.026")?6:7);RET(M(A(5))?0:0x8007000e,7);
}
if(IS("Device.023")||IS("Device.028")||IS("Device.029")||IS("Device.036")){
int tx=IS("Device.023");U n=IS("Device.036")?7:9,p=A(n-2);
if(!ok(p,4)||A(1)>4096||A(2)>4096)RET(0x8876086c,n);
U fmt=A(tx?5:3);
U bytes=pitchFor(A(1),fmt)*(fmt==DX1||fmt==DX3||fmt==DX5?(A(2)+3)/4:A(2));
M(p)=resource(A(1),A(2),fmt,bytes,tx?3:1);RET(M(p)?0:0x8007000e,n);
}
if(IS("BufDesc")&&ok(A(1),24)){U p=A(1),o=A(0);M(p)=M(o+24)==6?100:M(o+20);M(p+4)=M(o+24);M(p+8)=8;M(p+12)=0;M(p+16)=M(o+8);if(M(o+24)==6)M(p+20)=M(o+20);RET(0,2);}
if(IS("BufLock")&&ok(A(3),4)&&ok(A(0),12)){
if(A(1)>M(A(0)+8)||A(2)>M(A(0)+8)-A(1))RET(0x8876086c,5);
M(A(3))=M(A(0)+4)+A(1);RET(0,5);
}
if(IS("LockRect")||IS("TexLock")){
U n=IS("LockRect")?4:5,p=A(n-3);
if(!ok(p,8)||!ok(A(0),24))RET(0x8876086c,n);
M(p)=pitchFor(M(A(0)+12),M(A(0)+20));M(p+4)=M(A(0)+4);RET(0,n);
}
if(IS("GetSurface")&&ok(A(2),4)&&ok(A(0),24)){
U o=resource(1,1,0,4,1);if(!o)RET(0x8007000e,3);
heapfree(M(o+4));M(o+124)=A(0);M(A(0)+28)++;memcpy(ram+o+4,ram+A(0)+4,20);M(A(2))=o;RET(0,3);
}
if(IS("TexLevels"))RET(1,1);
if(IS("TexUnlock"))RET(0,2);
if(IS("UnlockRect")||IS("BufUnlock"))RET(0,1);
if(IS("Device.044")&&A(1)<512&&ok(A(2),64)){memcpy(transforms[A(1)],ram+A(2),64);RET(0,3);}
if(IS("Device.045")&&A(1)<512&&ok(A(2),64)){memcpy(ram+A(2),transforms[A(1)],64);RET(0,3);}
if(IS("Device.049")&&ok(A(1),68)){memcpy(material,ram+A(1),68);RET(0,2);}
if(IS("Device.051")&&A(1)<16&&ok(A(2),104)){memcpy(lights[A(1)],ram+A(2),104);RET(0,3);}
if(IS("Device.053")&&A(1)<16){enabled[A(1)]=A(2);RET(0,3);}
if(IS("Device.065")&&A(1)<16){textures[A(1)]=A(2);RET(0,3);}
if(IS("Device.067")&&A(1)<16&&A(2)<34){stages[A(1)][A(2)]=A(3);RET(0,4);}
if(IS("Device.069")&&A(1)<16&&A(2)<16){samplers[A(1)][A(2)]=A(3);RET(0,4);}
if(IS("Device.100")&&A(1)<16){for(U j=0;j<3;j++)streams[A(1)][j]=A(2+j);RET(0,5);}
if(IS("Device.104")){indices=A(1);RET(0,2);}
if(IS("Device.087")){decl=A(1);RET(0,2);}
if(IS("Device.092")){vs=A(1);RET(0,2);}
if(IS("Device.107")){ps=A(1);RET(0,2);}
if(IS("Device.090")&&ok(A(1),4)){M(A(1))=fvf;RET(0,2);}
if(IS("Device.086")&&ok(A(1),512)&&ok(A(2),4)){
U o=alloc(576);if(!o)RET(0x8007000e,3);M(o)=o+16;SLOT(o,1,"AddRef");SLOT(o,2,"Release");
SLOT(o,3,"ResDevice");SLOT(o,4,"Decl.Get");
U n=0;
while(n<64){U e=A(1)+8*n++;if((M(e)&65535)==255)break;}
M(o+4)=n;memcpy(ram+o+64,ram+A(1),8*n);M(A(2))=o;RET(0,3);
}
return -1;
}

/* No media decoder. Deliver completion for an empty movie stream. */
static U notifyMsg,notifyWnd,notifyParam,notifyReady,completed;
static int movie(char *name,U *args){
if(IS("CoCreateInstance")&&ok(A(0),16)&&M(A(0))==0xe436ebb3&&ok(A(4),4)){
U o=0xf0000;M(o)=o+16;M(A(4))=o;
SLOT(o,0,"GraphQuery");SLOT(o,1,"AddRef");SLOT(o,2,"Release");
SLOT(o,13,"GraphRender");
notifyMsg=notifyReady=completed=0;
puts("DirectShow: skipping intro video");
RET(0,5);
}
if(IS("GraphQuery")&&ok(A(1),16)&&ok(A(2),4)){
U id=M(A(1)),o=0;
if(id==0x36b73880){
o=0xf6000;M(o)=o+16;SLOT(o,10,"MovieDuration");SLOT(o,11,"MovieDuration");SLOT(o,12,"MovieDuration");
SLOT(o,14,"MovieSeek");SLOT(o,15,"MoviePositions");SLOT(o,9,"MovieSetting");SLOT(o,17,"MovieRate");
}else if(id==0x56a868b1){
o=0xf1000;M(o)=o+16;
SLOT(o,7,"MovieRun");SLOT(o,8,"MovieStop");SLOT(o,9,"MovieStop");SLOT(o,11,"MovieRender");
}else if(id==0x56a868c0||id==0x56a868b6){
o=0xf2000;M(o)=o+16;
SLOT(o,7,"MovieHandle");SLOT(o,8,"MovieEvent");SLOT(o,9,"MovieWait");
SLOT(o,12,"MovieFree");SLOT(o,13,"MovieNotify");
}else if(id==0x56a868b4){
o=0xf3000;M(o)=o+16;
for(int i=7;i<=31;i+=2)SLOT(o,i,"MovieSetting");
SLOT(o,36,"MovieSetting");SLOT(o,37,"MovieSetting");SLOT(o,39,"MoviePosition");SLOT(o,44,"MovieSetting");
}else if(id==0x56a868b3){
o=0xf4000;M(o)=o+16;SLOT(o,7,"MovieSetting");SLOT(o,9,"MovieSetting");
}else if(id==0x56a868b5){
o=0xf5000;M(o)=o+16;SLOT(o,10,"MovieWidth");SLOT(o,11,"MovieHeight");
}
if(!o){printf("Missing media interface %x\n",id);M(A(2))=0;RET(0x80004002,3);}
SLOT(o,0,"GraphQuery");SLOT(o,1,"AddRef");SLOT(o,2,"Release");
M(A(2))=o;RET(0,3);
}
if(IS("MovieDuration")||IS("MoviePositions")){
if(ok(A(1),8))M(A(1))=M(A(1)+4)=0;
if(IS("MoviePositions")&&ok(A(2),8))M(A(2))=M(A(2)+4)=0;
RET(0,IS("MovieDuration")?2:3);
}
if(IS("MovieSeek"))RET(0,5);
if(IS("MovieRate"))RET(0,3);
if(IS("GraphRender"))RET(0,3);
if(IS("MovieRender")||IS("MovieSetting"))RET(0,2);
if(IS("MoviePosition"))RET(0,5);
if(IS("MovieStop"))RET(0,1);
if(IS("MovieWidth")||IS("MovieHeight")||IS("MovieHandle")){
if(ok(A(1),4))M(A(1))=IS("MovieWidth")?800:IS("MovieHeight")?600:400;
RET(0,2);
}
if(IS("MovieRun")){notifyReady=completed=1;RET(0,1);}
if(IS("MovieNotify")){notifyWnd=A(1);notifyMsg=A(2);notifyParam=A(3);RET(0,4);}
if(IS("MovieFree"))RET(0,4);
if(IS("MovieWait")&&ok(A(2),4)){M(A(2))=1;RET(0,3);}
if(IS("MovieEvent")){
if(!completed)RET(0x80004004,5);
for(int j=1;j<=3;j++)if(ok(A(j),4))M(A(j))=j==1?1:0;
completed=0;RET(0,5);
}
if(IS("PeekMessageA")&&notifyReady&&notifyMsg&&ok(A(0),28)){
U p=A(0);M(p)=notifyWnd;M(p+4)=notifyMsg;M(p+8)=0;M(p+12)=notifyParam;M(p+16)=now;M(p+20)=M(p+24)=0;
if(A(4)&1)notifyReady=0;
RET(1,5);
}
return -1;
}

static int drawapi(char *name,U *args){
if(IS("lstrcatA")||IS("lstrcmpiA")){
U x=A(0),y=A(1);
if(!ok(x,1024)||!ok(y,1024))RET(0,2);
if(IS("lstrcmpiA")){
for(U i=0;i<1024;i++){
int a=ram[x+i],b=ram[y+i];
if(a>=65&&a<=90)a+=32;if(b>=65&&b<=90)b+=32;
if(a!=b||!a)RET(a-b,2);
}RET(0,2);
}
U i=0;while(i<1023&&ram[x+i])i++;
while(i<1023&&ram[y])ram[x+i++]=ram[y++];
ram[x+i]=0;RET(x,2);
}
if(IS("GetDriveTypeA"))RET(3,1);
if(IS("GetFileAttributesA")){err=2;RET(~0U,1);}
if(IS("FindNextFileA")){err=18;RET(0,2);}
if(IS("FindClose"))RET(1,1);
if(IS("RegQueryValueExA"))RET(2,6);
if(IS("RegSetValueExA"))RET(5,6);
if(IS("WriteFile")){if(A(0)<16&&ok(A(1),A(2))&&ok(A(3),4)){if(!frames)printf("Report %.*s\n",(int)A(2),ram+A(1));M(A(3))=A(2);RET(1,5);}err=5;RET(0,5);}
if(IS("FlushFileBuffers"))RET(0,1);
if(IS("DeleteFileA"))RET(0,1);
if(IS("GetTimeFormatA")||IS("GetDateFormatA"))RET(0,6);
if(IS("GetEnvironmentStringsA"))RET(0x41000,0);
if(IS("MapVirtualKeyA"))RET(0,2);



if(IS("wsprintfA")&&ok(A(0),1024)&&ok(A(1),256)){
B *fmt=ram+A(1),*out=ram+A(0);U n=0,arg=2;
for(U j=0;j<250&&fmt[j]&&n<1023;j++){
if(fmt[j]!='%'){out[n++]=fmt[j];continue;}
j++;if(fmt[j]=='%'){out[n++]='%';continue;}
int pad=fmt[j]=='0'?'0':' ',width=0;
while(j<250&&fmt[j]>='0'&&fmt[j]<='9')width=width*10+fmt[j++]-'0';
if(fmt[j]=='l')j++;
if(arg>=14)break;
U v=A(arg);arg++;
if(fmt[j]=='s'){
for(U k=0;k<1024&&ok(v+k,1)&&ram[v+k]&&n<1023;k++)out[n++]=ram[v+k];
}else if(fmt[j]=='c')out[n++]=v;else{
U div=fmt[j]=='X'||fmt[j]=='x'?16:10;
if((fmt[j]=='d'||fmt[j]=='i')&&(int)v<0){out[n++]='-';v=-v;}
char tmp[16];int i=0;
do{tmp[i++]=(fmt[j]=='X'?"0123456789ABCDEF":"0123456789abcdef")[v%div];v/=div;}while(v);
while(width-->i&&n<1023)out[n++]=pad;
while(i&&n<1023)out[n++]=tmp[--i];
}
}
out[n]=0;RET(n,0);
}


if(IS("Device.016")&&ok(A(1),56)){
U w=M(A(1)),h=M(A(1)+4);
if(w>1024||h>768)RET(0x8876086c,2);
if(w)width=w;if(h)height=h;
if(colorbuf&&(M(colorbuf+12)!=width||M(colorbuf+16)!=height))colorbuf=depthbuf=0;
activeRT=colorbuf;activeZ=depthbuf;
for(int j=0;j<16;j++)textures[j]=0;
RET(0,2);
}


static U gamma[384],cliprect[4];
if(IS("Device.005"))RET(0,1);
if(IS("Device.012"))RET(0,2);
if(IS("Device.021")&&ok(A(3),1536)){memcpy(gamma,ram+A(3),1536);RET(0,4);}
if(IS("Device.022")&&ok(A(2),1536)){memcpy(ram+A(2),gamma,1536);RET(0,3);}
if(IS("Device.075")&&ok(A(1),16)){memcpy(cliprect,ram+A(1),16);RET(0,2);}
if(IS("Device.076")&&ok(A(1),16)){memcpy(ram+A(1),cliprect,16);RET(0,2);}
if(IS("Device.064")&&A(1)<16&&ok(A(2),4)){M(A(2))=textures[A(1)];RET(0,3);}
if(IS("Device.066")&&A(1)<16&&A(2)<34&&ok(A(3),4)){M(A(3))=stages[A(1)][A(2)];RET(0,4);}
if(IS("Device.068")&&A(1)<16&&A(2)<16&&ok(A(3),4)){M(A(3))=samplers[A(1)][A(2)];RET(0,4);}
if(IS("Device.070")&&ok(A(1),4)){M(A(1))=1;RET(0,2);}
if(IS("Device.077"))RET(0,2);
if(IS("Device.078"))RET(1,1);
if(IS("Device.118"))RET(0x8876086a,3);
if(IS("Device.091")||IS("Device.106"))RET(0x8876086a,3);
if(IS("Device.015"))RET(1,1);
if(IS("Device.013")||IS("Device.014"))RET(0x8876086c,3);


if(IS("InputDevice")&&ok(A(1),16)&&ok(A(2),4)){
U guid=M(A(1)),o=guid==0x6f1d2b61?0xd2000:0xd3000;
printf("DirectInput device %x\n",guid);
if(guid!=0x6f1d2b61&&guid!=0x6f1d2b60)RET(0x80070002,4);
M(A(2))=o;M(o)=o+16;
SLOT(o,1,"AddRef");SLOT(o,2,"Release");SLOT(o,3,"DI.Caps");
SLOT(o,4,"DI.Enum");SLOT(o,6,"DI.Property");SLOT(o,7,"DI.Acquire");SLOT(o,8,"DI.Acquire");
SLOT(o,9,"DI.State");SLOT(o,10,"DI.Data");SLOT(o,11,"DI.Format");SLOT(o,12,"DI.Format");
SLOT(o,13,"DI.Coop");SLOT(o,25,"DI.Acquire");RET(0,4);
}
if(IS("DI.Caps")&&ok(A(1),44)){
U p=A(1);M(p+4)=1;M(p+8)=A(0)==0xd2000?19:18;M(p+12)=A(0)==0xd2000?0:3;M(p+16)=A(0)==0xd2000?256:3;
RET(0,2);
}
if(IS("DI.Acquire"))RET(0,1);
if(IS("DI.Format"))RET(0,2);
if(IS("DI.Enum"))RET(0,4);
if(IS("DI.Property")||IS("DI.Coop"))RET(0,3);
if(IS("DI.State")&&ok(A(2),A(1))&&A(1)<=256){for(U i=0;i<A(1);i++)ram[A(2)+i]=0;
if(A(0)==0xd3000&&A(1)>=16){
U p=A(2);M(p)=mouse.dx;M(p+4)=mouse.dy;M(p+8)=mouse.dz;
ram[p+12]=mouse.left?128:0;ram[p+13]=mouse.right?128:0;
mouse.dx=mouse.dy=mouse.dz=0;
}
if(A(0)==0xd2000&&A(1)==256&&held&&scan&&frames<releaseAt)ram[A(2)+(scan&127)+((scan&256)?128:0)]=128;
RET(0,3);}
if(IS("DI.Data")&&ok(A(3),4)){M(A(3))=0;RET(0,5);}


if(IS("WSAStartup")&&ok(A(1),400)){
M(A(1))=(A(0)&65535)|0x02020000;
memcpy(ram+A(1)+4,"Astra offline",14);RET(0,2);
}
if(IS("WSACleanup"))RET(0,0);
if(IS("WSAGetLastError"))RET(10050,0);
if(IS("socket"))RET(~0U,3);
if(IS("closesocket"))RET(~0U,1);
if(IS("DirectSoundCreate8")){puts("DirectSound: no output driver");RET(0x88780078,3);}
if(IS("GetLocalTime")&&ok(A(0),16)){U p=A(0);M(p)=0x000107e6;M(p+4)=0x10006;M(p+8)=12;M(p+12)=0;RET(0,1);}


if((IS("LoadLibraryA")||IS("GetModuleHandleA"))&&A(0)&&ok(A(0),64)){
char *s=(char*)ram+A(0);
if(same(s,"dpnhpast.dll")){puts("DirectPlay NAT stub: offline");RET(0xc0000,1);}
if(same(s,"dinput8.dll"))RET(0xd0000,1);
}
if(IS("GetProcAddress")&&ok(A(1),64)){
char *s=(char*)ram+A(1);
if(A(0)==0xc0000&&same(s,"DllGetClassObject"))RET(gate("DllGetClassObject"),2);
if(A(0)==0xd0000&&same(s,"DirectInput8Create"))RET(gate("DirectInput8Create"),2);
}
if(IS("DllGetClassObject"))RET(0x80040111,3);
if(IS("DirectInput8Create")&&ok(A(3),4)){
U o=0xd1000;M(o)=o+16;M(A(3))=o;
SLOT(o,1,"AddRef");SLOT(o,2,"Release");SLOT(o,3,"InputDevice");SLOT(o,4,"EnumDevices");
RET(0,5);
}
if(IS("EnumDevices"))RET(0,5);
if(IS("InputDevice"))RET(0x80070002,4);
if(IS("CoCreateInstance")){printf("COM request %x\n",M(A(0)));RET(0x80040154,5);}
if(IS("GetLastError"))RET(err,0);
if(IS("IsBadReadPtr")||IS("IsBadWritePtr"))RET(!ok(A(0),A(1)),2);
if(IS("IsBadCodePtr"))RET(!ok(A(0),1),1);


if((IS("LoadLibraryA")||IS("GetModuleHandleA"))&&A(0)&&ok(A(0),64)&&same((char*)ram+A(0),"d3d8.dll"))RET(0xb0000,1);
if(IS("GetProcAddress")&&A(0)==0xb0000&&ok(A(1),64)&&same((char*)ram+A(1),"Direct3DCreate8"))RET(gate("Direct3DCreate8"),2);
if(IS("Direct3DCreate8")||IS("Direct3DCreate9")){
int v=IS("Direct3DCreate8")?8:9;
printf("Direct3D %d, SDK %u\n",v,A(0));
M(D3)=D3+16;SLOT(D3,1,"AddRef");SLOT(D3,2,"Release");
SLOT(D3,4,"AdapterCount");SLOT(D3,5,"AdapterID");
SLOT(D3,6,v==8?"Modes8":"Modes9");SLOT(D3,7,v==8?"Enum8":"Enum9");
SLOT(D3,8,"DisplayMode");SLOT(D3,9,"DeviceType");SLOT(D3,10,"DeviceFormat");
SLOT(D3,11,v==8?"Samples8":"Samples9");SLOT(D3,12,"DepthStencil");
SLOT(D3,v==8?13:14,"DeviceCaps");SLOT(D3,v==8?14:15,"Monitor");
if(v==8)RET(D3,1); return -1;
}
if(IS("AdapterCount"))RET(1,1);
if(IS("AdapterID")&&ok(A(3),1100)){
U p=A(3);memcpy(ram+p,"astra",6);memcpy(ram+p+512,"Astra software rasterizer",26);
memcpy(ram+p+1024,"DISPLAY1",9);RET(0,4);
}
if(IS("Modes9"))RET(A(2)==22?2:0,3);
if(IS("Modes8"))RET(2,2);
if(IS("DisplayMode")||IS("Enum8")||IS("Enum9")){
U n=IS("DisplayMode")?3:IS("Enum8")?4:5,p=A(n-1);
if(!ok(p,16))RET(0x8876086c,n);
U i=n==3?0:A(n-2);M(p)=i?800:800;M(p+4)=i?600:450;M(p+8)=60;M(p+12)=22;RET(0,n);
}
if(IS("DeviceType"))RET(A(4)>=20&&A(4)<=26?0:0x8876086a,6);
if(IS("DeviceFormat")){U f=A(6);RET(f==DX1||f==DX3||f==DX5||(f>=20&&f<=26)||f==75||f==77||f==80||f==71||f==40||f==41||f==28||f==50?0:0x8876086a,7);}
if(IS("Samples9")||IS("Samples8"))RET(A(5)==0?0:0x8876086a,IS("Samples9")?7:6);
if(IS("DepthStencil"))RET(A(5)==75||A(5)==77||A(5)==80||A(5)==71?0:0x8876086a,6);
if(IS("Monitor"))RET(1,2);
if(IS("DeviceCaps")&&ok(A(3),212)){
U p=A(3);for(U j=0;j<212;j++)ram[p+j]=0;
M(p)=A(2);M(p+4)=A(1);M(p+88)=4096;M(p+92)=4096;M(p+180)=256;M(p+56)=0x200;M(p+144)=0x100200f;M(p+148)=M(p+152)=2;
RET(0,4);
}


if((IS("LoadLibraryA")||IS("GetModuleHandleA"))&&A(0)&&ok(A(0),64)){
char *s=(char*)ram+A(0);
if(same(s,"ddraw.dll")||same(s,"ddraw"))RET(0xa0000,1);
if(same(s,"d3d9.dll"))RET(0x80000,1);
if(!frames&&IS("LoadLibraryA"))printf("Library request: %.60s\n",s);
}
if(IS("FreeLibrary"))RET(1,1);
if(IS("GetProcAddress")&&A(0)==0xa0000&&ok(A(1),64)){
char *s=(char*)ram+A(1);
if(IS("GetProcAddress")&&same(s,"DirectDrawCreate"))RET(gate("DirectDrawCreate"),2);
if(same(s,"DirectDrawCreateEx"))RET(gate("DirectDrawCreateEx"),2);
printf("DDraw export: %.60s\n",s);
}
if(IS("DirectDrawCreate")||IS("DirectDrawCreateEx")){
if(!ok(A(1),4))RET(0x80070057,IS("DirectDrawCreate")?3:4);
M(DD)=DD+16;M(A(1))=DD;
SLOT(DD,0,"DD.Query");SLOT(DD,1,"AddRef");SLOT(DD,2,"Release");
SLOT(DD,6,"DD.CreateSurface");SLOT(DD,11,"DD.GetCaps");SLOT(DD,12,"DD.GetDisplayMode");
SLOT(DD,20,"DD.SetCooperativeLevel");SLOT(DD,23,"DD.GetAvailableVidMem");
puts("DirectDraw: software display 800x450");
RET(0,IS("DirectDrawCreate")?3:4);
}
if(IS("DD.Query")||IS("Surface.Query")){
if(!ok(A(2),4)||!ok(A(1),16))RET(0x80004002,3);
U id=M(A(1));
if(id==0||id==0x6c14db80||id==0xb3a6f3e0||id==0x9c59509a||id==0x15e65ec0||
id==0x6c14db81||id==0x57805885||id==0xda044e00||id==0x0b2b8630||id==0x06675a80){
M(A(2))=A(0);RET(0,3);
}
printf("Unsupported COM interface %x\n",id);M(A(2))=0;RET(0x80004002,3);
}
if(IS("AddRef")||IS("Release")){
U o=A(0);
if(o>=0x2000010&&ok(o,160)&&M(o-4)==0x41565231){
if(IS("AddRef")){M(o+28)++;RET(M(o+28),1);}
if(o==colorbuf||o==depthbuf)RET(1,1);
if(M(o+28))M(o+28)--;
U left=M(o+28);
if(!left){
U parent=M(o+124);
if(!parent)heapfree(M(o+4));
else if(ok(parent,160)&&M(parent+28)&&!--M(parent+28)){heapfree(M(parent+4));M(parent-4)=0;heapfree(parent);}
M(o-4)=0;heapfree(o);
}
RET(left,1);
}
static U ptr[16384],refs[16384];
U h=(A(0)>>4)%16384;
for(U j=0;j<16384;j++){
if(!ptr[h]||ptr[h]==A(0)){
if(!ptr[h]){ptr[h]=A(0);refs[h]=1;}
if(IS("AddRef")){if(!refs[h])refs[h]=1;refs[h]++;}
else if(refs[h])refs[h]--;
RET(refs[h],1);
}
h=(h+1)%16384;
}
RET(0,1);
}

if(IS("DD.SetCooperativeLevel"))RET(0,3);
if(IS("DD.GetAvailableVidMem")){
if(A(2)&&ok(A(2),4))M(A(2))=SIZE-0x2000000;
if(A(3)&&ok(A(3),4))M(A(3))=SIZE-hp;
RET(0,4);
}
if(IS("DD.GetCaps")){
for(int j=1;j<=2;j++)if(A(j)&&ok(A(j),380)){M(A(j)+60)=SIZE-0x2000000;M(A(j)+64)=SIZE-hp;}
RET(0,3);
}
if(IS("DD.GetDisplayMode")&&ok(A(1),124)){desc(A(1),M(A(1))==108?108:124);RET(0,2);}
if(IS("DD.CreateSurface")&&ok(A(2),4)){
if(!displaymem)displaymem=alloc(800*450*4);
if(!displaymem)RET(0x8007000e,4);
M(SURF)=SURF+16;M(A(2))=SURF;
SLOT(SURF,0,"Surface.Query");SLOT(SURF,1,"AddRef");SLOT(SURF,2,"Release");
SLOT(SURF,22,"Surface.Desc");SLOT(SURF,25,"Surface.Lock");SLOT(SURF,32,"Surface.Unlock");
RET(0,4);
}
if(IS("Surface.Desc")&&ok(A(1),124)){desc(A(1),M(A(1))==108?108:124);RET(0,2);}
if(IS("Surface.Lock")&&ok(A(2),124)){
desc(A(2),M(A(2))==108?108:124);M(A(2)+36)=displaymem;RET(0,5);
}
if(IS("Surface.Unlock")){syscall(600L,ram+displaymem);RET(0,2);}
return -1;
}

typedef struct {char path[120];U offset,len;} Entry;
static Entry directory[4096];
static U entries;
typedef struct {U id,start;B meta[4804];} Bank;
static Bank *banks;
static int nb;
static struct {char path[28];U size;} sfx[25];
static int world(void){

banks=malloc(4<<20);if(!banks||dvd(5,sfx,sizeof(sfx),0)!=sizeof(sfx))return 0;
long amount=dvd(5,banks,4<<20,sizeof(sfx));if(amount<=0)return 0;nb=amount/sizeof(Bank);

if(dvd(6,&entries,4,0)!=4||entries>=4096)return 0;
int n=dvd(6,directory,entries*128,4);
return n==entries*128;
}
static int api(char *name,U *args){
static U sizes[96]={940064768,66738176,150024192,26947584,270096384},pos[96],total,lastread,offsets[96],used[96];
static char *paths[4]={"gta3.img","player.img","gta_int.img","cutscene.img"};
if(IS("CloseHandle")&&A(0)>=105&&A(0)<196){used[A(0)-100]=0;RET(1,1);}
if(IS("CreateFileA")&&ok(A(0),256)){
char path[257];U i=0;
while(i<256&&ram[A(0)+i]){char c=ram[A(0)+i];path[i++]=c==47?92:c>=65&&c<=90?c+32:c;}
while(i&&(unsigned char)path[i-1]<=32)i--;
path[i]=0;char *p=path;
while(*p==' ')p++;
if(p[0]=='.'&&p[1]==92)p+=2;
if(p[0]=='c'&&p[1]==58&&p[2]==92)p+=3;
for(U j=0;j<25;j++)if(!strcmp(p,sfx[j].path)&&strcmp(p,"audio\\sfx\\feet")&&strcmp(p,"audio\\sfx\\genrl")){
used[71+j]=1;sizes[71+j]=sfx[j].size;pos[71+j]=0;RET(171+j,7);
}
for(U j=0;j<entries;j++){
char *key=directory[j].path;
char *leaf=key;for(U k=0;key[k];k++)if(key[k]==92)leaf=key+k+1;
if(strcmp(p,leaf)&&strcmp(p,key)&&!(key[0]=='d'&&key[1]=='a'&&key[2]=='t'&&key[3]=='a'&&key[4]==92&&!strcmp(p,key+5)))continue;
for(i=5;i<71;i++)if(!used[i]){
used[i]=1;offsets[i]=directory[j].offset;sizes[i]=directory[j].len;pos[i]=0;
if(!frames)printf("Open %s access %x\n",key,A(1));RET(100+i,7);
}
err=4;RET(~0U,7);
}
if(!strcmp(p,"anim\\cuts.img")||!strcmp(p,"cuts.img")){pos[4]=0;RET(104,7);}
for(i=0;i<4;i++){
char *q="models\\";U j=0;while(q[j]&&q[j]==p[j])j++;
if(j==7&&!strcmp(p+j,paths[i])){pos[i]=0;if(!frames)printf("Open %s (%u bytes)\n",path,sizes[i]);RET(100+i,7);}
}
}
if(IS("ReadFile")||IS("GetFileSize")||IS("SetFilePointer")){
U i=A(0)-100;
if(i>=96||(i>=5&&!used[i])){err=6;if(IS("ReadFile"))RET(0,5);if(IS("GetFileSize"))RET(~0U,2);RET(~0U,4);}
if(IS("GetFileSize")){if(A(1)&&ok(A(1),4))M(A(1))=0;RET(sizes[i],2);}
if(IS("SetFilePointer")){
U p=(A(3)==2?sizes[i]:A(3)==1?pos[i]:0)+A(1);
if(p>sizes[i]){err=87;RET(~0U,4);}pos[i]=p;RET(p,4);
}
U off=pos[i],dst=A(1),len=A(2),done=0;
if(A(4)){if(!ok(A(4),20))RET(0,5);off=M(A(4)+8);}
if(off>sizes[i]||!ok(dst,len))RET(0,5);
if(len>sizes[i]-off)len=sizes[i]-off;
while(done<len){
U chunk=len-done;if(chunk>65536)chunk=65536;
long got;
if(i>=71){
U start=off+done,end=start+chunk;
for(U j=0;j<chunk;j++)ram[dst+done+j]=0;
for(int j=0;j<nb;j++){
Bank *b=banks+j;
if(b->id!=i-71||b->start>=end||b->start+4804<=start)continue;
U s=b->start>start?b->start:start,e=b->start+4804<end?b->start+4804:end;
memcpy(ram+dst+done+s-start,b->meta+s-b->start,e-s);
}
got=chunk;
}else if(i>=5){

got=dvd(6,ram+dst+done,chunk,(long)offsets[i]+off+done);
}else got=dvd(i,ram+dst+done,chunk,(long)off+done);
if(got<=0||got>chunk){puts("Archive read error");RET(0,5);}
done+=got;
}
if(!A(4))pos[i]=off+done;else {M(A(4))=0;M(A(4)+4)=done;}
if(A(3)&&ok(A(3),4))M(A(3))=done;
if(!total)printf("ReadFile: %u bytes at offset %u\n",done,off);
lastread=done;total+=done;RET(1,5);
}


if(IS("GetOverlappedResult")&&A(0)>=100&&A(0)<196&&ok(A(2),4)){
M(A(2))=A(1)&&ok(A(1),8)?M(A(1)+4):lastread;RET(1,4);
}
if(IS("WaitForSingleObject")||IS("WaitForSingleObjectEx"))RET(0,IS("WaitForSingleObject")?2:3);
if(IS("GetModuleHandleA")||IS("LoadLibraryA")){
if(!A(0))RET(base,1);
if(ok(A(0),64)){
char *s=(char*)ram+A(0);
if(!strcmp(s,"kernel32.dll")||!strcmp(s,"KERNEL32.DLL")||!strcmp(s,"KERNEL32.dll"))RET(0x70000,1);
if(!strcmp(s,"d3d9.dll"))RET(0x80000,1);
}
err=126;RET(0,1);
}
if(IS("GetProcAddress")){
if(A(0)==0x80000&&ok(A(1),32)&&!strcmp((char*)ram+A(1),"Direct3DCreate9"))RET(gate("Direct3DCreate9"),2);
err=127;RET(0,2);
}
if(IS("SetUnhandledExceptionFilter"))RET(0,1);
if(IS("GetACP"))RET(1252,0);
if(IS("GetOEMCP"))RET(437,0);
if(IS("GetCPInfo")&&ok(A(1),20)){
M(A(1))=1;M(A(1)+4)=63;M(A(1)+8)=M(A(1)+12)=M(A(1)+16)=0;RET(1,2);
}
if(IS("IsValidCodePage"))RET(A(0)==1252||A(0)==437,1);
if(IS("GetUserDefaultLCID")||IS("GetSystemDefaultLCID"))RET(0x409,0);
if(IS("GetModuleFileNameA")&&ok(A(1),11)&&A(2)>=11){
memcpy(ram+A(1),ram+0x40000,11);RET(10,3);
}
if(IS("GetCurrentDirectoryA")&&ok(A(1),4)&&A(0)>=4){M(A(1))=0x5c3a43;RET(3,2);}
if(IS("GetSystemTimeAsFileTime")&&ok(A(0),8)){
*(unsigned long long*)(ram+A(0))=133000000000000000ULL+steps;RET(0,1);
}
if(IS("GetTickCount")||IS("timeGetTime"))RET(steps/512+now,0);
if(IS("timeBeginPeriod")||IS("timeEndPeriod"))RET(0,1);
if(IS("QueryPerformanceCounter")||IS("QueryPerformanceFrequency")){
if(!ok(A(0),8))RET(0,1);
*(unsigned long long*)(ram+A(0))=IS("QueryPerformanceCounter")?(10000ULL*now+20ULL*steps):10000000ULL;RET(1,1);
}
if(IS("GetSystemInfo")&&ok(A(0),36)){
U p=A(0);M(p)=0;M(p+4)=4096;M(p+8)=65536;M(p+12)=SIZE-1;M(p+16)=1;
M(p+20)=1;M(p+24)=586;M(p+28)=65536;M(p+32)=6;RET(0,1);
}
if(IS("IsProcessorFeaturePresent"))RET(A(0)==6||A(0)==10,1);
if(IS("InterlockedIncrement")&&ok(A(0),4))RET(++M(A(0)),1);
if(IS("InterlockedDecrement")&&ok(A(0),4))RET(--M(A(0)),1);
if(IS("InterlockedExchange")&&ok(A(0),4)){U v=M(A(0));M(A(0))=A(1);RET(v,2);}
if(IS("WideCharToMultiByte")||IS("MultiByteToWideChar")){
U src=A(2),n=A(3),dst=A(4),cap=A(5),step=IS("WideCharToMultiByte")?2:1;
if(n==~0U){n=0;while(n<65536&&ok(src+n*step,2)){if(!ram[src+n++*step])break;}}
if(n>65536||!ok(src,n*step))RET(0,step==2?8:6);
if(cap){
if(cap<n||!ok(dst,n*(3-step)))RET(0,step==2?8:6);
for(U j=0;j<n;j++){ram[dst+j*(3-step)]=ram[src+j*step];if(step==1)ram[dst+j*2+1]=0;}
}
RET(n,step==2?8:6);
}
if(IS("LocalAlloc"))RET(alloc(A(1)),2);
if(IS("LocalFree"))RET(0,1);
if(IS("VirtualAlloc")){
if(!A(0)){hp=(hp+65551)&~65535U;hp-=16;RET(alloc(A(1)),4);}
if(A(0)>=0x2000000&&ok(A(0),A(1)))RET(A(0),4);RET(0,4);
}
if(IS("VirtualFree"))RET(1,3);
if(IS("SetErrorMode"))RET(0,1);
if(IS("SetConsoleCtrlHandler"))RET(1,2);
if(IS("FindWindowA"))RET(0,2);
if(IS("GetKeyboardLayout"))RET(0x04090409,1);
if(IS("RegOpenKeyExA"))RET(2,5);
if(IS("RegOpenKeyA"))RET(2,3);
if(IS("RegCloseKey"))RET(0,1);
if(IS("GetFileAttributesA")){err=2;RET(~0U,1);}
if(IS("CreateFileA")||IS("CreateFileW")){
static int misses;if(!frames&&misses++<8&&ok(A(0),128))printf("File requested: %.120s\n",ram+A(0));
err=2;RET(~0U,7);
}
if(IS("MessageBoxA")&&ok(A(1),128))printf("Window: %.120s\n",ram+A(1));

if(IS("GetStringTypeW")&&ok(A(1),2*A(2))&&ok(A(3),2*A(2))&&A(2)<65536){
for(U i=0;i<A(2);i++){
int c=w(ram+A(1)+2*i),f=0;
if(c>='A'&&c<='Z')f=257;else if(c>='a'&&c<='z')f=258;
else if(c>='0'&&c<='9')f=132;else if(c<32)f=32;else if(c==32)f=72;else f=16;
if((c>='a'&&c<='f')||(c>='A'&&c<='F'))f|=128;
if(c>=9&&c<=13)f|=8;
*(unsigned short*)(ram+A(3)+2*i)=f;
}RET(1,4);
}
if(IS("LCMapStringW")||IS("LCMapStringA")){
U src=A(2),n=A(3),dst=A(4),cap=A(5),step=IS("LCMapStringW")?2:1;
if(n==~0U){n=0;while(n<65536&&ok(src+n*step,2)){if(!ram[src+n++*step])break;}}
if(n>65536||!ok(src,n*step))RET(0,6);
if(cap){
if(cap<n||!ok(dst,n*step))RET(0,6);
for(U j=0;j<n;j++){
U c=ram[src+j*step];
if((A(1)&256)&&c>=65&&c<=90)c+=32;
if((A(1)&512)&&c>=97&&c<=122)c-=32;
ram[dst+j*step]=c;if(step==2)ram[dst+j*2+1]=0;
}
}RET(n,6);
}
if(IS("GetLocaleInfoA")||IS("GetLocaleInfoW")){err=87;RET(0,4);}
if(IS("IsValidLocale"))RET(A(0)==0x409,2);
if(IS("GetTimeZoneInformation")&&ok(A(0),172))RET(0,1);
if(IS("GetLocalTime")&&ok(A(0),16)){U p=A(0);M(p)=0x000107e6;M(p+4)=0x10006;M(p+8)=12;M(p+12)=0;RET(0,1);}
if(IS("CreateMutexA")){err=0;RET(alloc(16),3);}
if(IS("CreateEventA")||IS("CreateSemaphoreA")){err=0;RET(alloc(16),4);}
if(IS("CloseHandle")||IS("ReleaseMutex"))RET(1,1);
if(IS("GetDriveTypeA"))RET(3,1);
if(IS("GetLogicalDriveStringsA")&&A(0)<5)RET(5,2);
if(IS("GetLogicalDriveStringsA")&&A(0)>=5&&ok(A(1),5)){M(A(1))=0x5c3a43;ram[A(1)+4]=0;RET(4,2);}
if(IS("GlobalMemoryStatus")&&ok(A(0),32)){
U p=A(0);M(p)=32;M(p+4)=hp*100/SIZE;M(p+8)=M(p+16)=M(p+24)=SIZE;
M(p+12)=M(p+20)=M(p+28)=SIZE-hp;RET(0,1);
}
if(IS("CoInitialize"))RET(0,1);
if(IS("CoUninitialize"))RET(0,0);
if(IS("FindFirstFileA")){err=2;RET(~0U,2);}
if(IS("GetFileSize")){err=6;RET(~0U,2);}
if(IS("OutputDebugStringA")&&ok(A(0),128)){printf("%.120s\n",ram+A(0));RET(0,1);}

if(IS("SystemParametersInfoA")){
if(A(0)==48&&ok(A(2),16)){U p=A(2);M(p)=M(p+4)=0;M(p+8)=width;M(p+12)=height;RET(1,4);}
err=87;RET(0,4);
}
if(IS("GetClientRect")||IS("GetWindowRect")){
if(ok(A(1),16)){U p=A(1);M(p)=M(p+4)=0;M(p+8)=width;M(p+12)=height;RET(1,2);}
RET(0,2);
}
if(IS("RegisterClassA")&&ok(A(0),40)){windowProc=M(A(0)+4);RET(1,1);}
if(IS("CreateWindowExA")){
if(ok(A(2),128))printf("Window requested: %.120s\n",ram+A(2));
RET(0x60000,12);
}
if(IS("LoadIconA")||IS("LoadCursorA"))RET(0,2);
if(IS("GetKeyState")){
static U polls;
if((polls++&127)==0&&steps-lastframe>250000){
long k=syscall(604L);
if(k==113){syscall(600L,0L);puts("Stopped by user");return 0;}
if(k>0){printf("Key %u\n",(U)k);keycode=held=vk(k);until=steps+10000;}
}
if(steps-lastframe==50000)printf("Waiting on virtual key %u at %x\n",A(0),args[0]);
RET((frames<releaseAt||steps<until)&&A(0)==held?0xffff8001:0,1);
}
if(IS("GetMenu")||IS("IsIconic"))RET(0,1);
if(IS("GetCursorPos")&&ok(A(0),8)){M(A(0))=px;M(A(0)+4)=py;RET(1,1);}
if(IS("SetCursorPos")){if(A(0)<width&&A(1)<height){px=A(0);py=A(1);}RET(1,2);}
if(IS("ShowWindow")||IS("SetWindowTextA")||IS("ClientToScreen"))RET(1,2);
if(IS("AdjustWindowRect"))RET(1,3);
if(IS("AdjustWindowRectEx"))RET(1,4);
if(IS("SetWindowPos"))RET(1,7);
if(IS("UpdateWindow")||IS("SetFocus")||IS("SetForegroundWindow")||IS("DestroyWindow")||IS("ClipCursor"))RET(1,1);
if(IS("SetCursor")||IS("ShowCursor")||IS("SetCapture"))RET(0,1);
if(IS("ReleaseCapture"))RET(1,0);
static U activation;
if(IS("PeekMessageA")&&windowProc&&activation<3&&ok(A(0),28)){
U p=A(0);M(p)=0x60000;M(p+4)=activation==0?28:activation==1?6:7;
M(p+8)=activation==2?0:1;M(p+12)=0;M(p+16)=now;M(p+20)=M(p+24)=0;
if(A(4)&1)activation++;
RET(1,5);
}
if(IS("PeekMessageA")&&keycode&&(keycode<65536||frames>=releaseAt)&&ok(A(0),28)){
U p=A(0);M(p)=0x60000;M(p+4)=keycode>65535?257:256;M(p+8)=keycode&65535;
M(p+12)=(keycode>65535?0xc0000001:1)|(scan<<16);M(p+16)=now;M(p+20)=M(p+24)=0;
if(A(4)&1)keycode=keycode>65535?0:keycode+65536;
RET(1,5);
}
if(IS("PeekMessageA"))RET(0,5);
if(IS("TranslateMessage"))RET(0,1);
if(IS("DefWindowProcA"))RET(0,4);
if(IS("DispatchMessageA")&&ok(A(0),28)&&windowProc&&regs[4]>32){
U p=A(0),sp=regs[4]-12;M(sp)=args[0];
for(U j=0;j<4;j++)M(sp+4+j*4)=M(p+j*4);
regs[4]=sp;regs[8]=windowProc;return 1;
}
if(IS("GetWindowLongA"))RET(0,2);
if(IS("SetWindowLongA"))RET(0,3);
if(IS("SetTimer"))RET(0,4);
if(IS("GetWindowPlacement"))RET(0,2);
if(IS("GetFullPathNameA")&&ok(A(0),256)&&ok(A(2),256)&&A(1)>=256){
U n=0,last=0;
while(n<255&&ram[A(0)+n]){if(ram[A(0)+n]==92)last=n+1;ram[A(2)+n]=ram[A(0)+n];n++;}
ram[A(2)+n]=0;if(A(3)&&ok(A(3),4))M(A(3))=A(2)+last;RET(n,4);
}
if(IS("SetCurrentDirectoryA")||IS("CreateDirectoryA"))RET(0,IS("SetCurrentDirectoryA")?1:2);
if(IS("GetSystemDirectoryA")&&ok(A(0),20)&&A(1)>=20){memcpy(ram+A(0),"C:\\Windows\\System32",20);RET(19,2);}
if(IS("GetVolumeInformationA"))RET(0,8);
if(IS("FindResourceA")||IS("FindResourceW")){err=1813;RET(0,3);}
if(IS("RegCreateKeyExA"))RET(5,9);
if(IS("GetDiskFreeSpaceA"))RET(0,5);
if(IS("Sleep"))RET(0,1);
if(IS("timeGetDevCaps")&&ok(A(0),8)){M(A(0))=1;M(A(0)+4)=1000;RET(0,2);}
if(IS("lstrlenA")&&ok(A(0),256)){U n=0;while(n<256&&ram[A(0)+n])n++;RET(n,1);}
if(IS("lstrcpyA")&&ok(A(0),256)&&ok(A(1),256)){U n=0;while(n<256){if(!(ram[A(0)+n]=ram[A(1)+n]))break;n++;}RET(A(0),2);}
if(IS("GetModuleHandleA")&&A(0)&&ok(A(0),128))printf("Module: %.120s\n",ram+A(0));

if(IS("Direct3DCreate9")){
M(D3)=D3+16;M(D3+16+16*4)=gate("CreateDevice");
M(DEV)=DEV+16;
M(DEV+16+43*4)=gate("Clear");M(DEV+16+41*4)=gate("BeginScene");
M(DEV+16+42*4)=gate("EndScene");M(DEV+16+17*4)=gate("Present");
M(DEV+16+89*4)=gate("SetFVF");M(DEV+16+83*4)=gate("DrawPrimitiveUP");
RET(D3,1);
}
if(IS("CreateDevice")&&ok(A(6),4)&&ok(A(5),56)){
width=M(A(5));height=M(A(5)+4);
printf("CreateDevice: %ux%u format %u\n",width,height,M(A(5)+8));
if(!width)width=800;if(!height)height=450;
if(width>1024||height>768)RET(0x8876086a,7);
for(U i=0;i<119;i++)if(!M(DEV+16+4*i)){
char *s=method[i];memcpy(s,"Device.000",11);
s[7]+=i/100;s[8]+=i/10%10;s[9]+=i%10;
SLOT(DEV,i,s);
}
SLOT(DEV,1,"AddRef");SLOT(DEV,2,"Release");
SLOT(DEV,3,"TestCooperativeLevel");SLOT(DEV,4,"TextureMem");
SLOT(DEV,6,"GetD3D");SLOT(DEV,7,"Device.GetCaps");
SLOT(DEV,8,"Device.Display");SLOT(DEV,9,"Creation");
SLOT(DEV,47,"Viewport");SLOT(DEV,48,"GetViewport");
SLOT(DEV,57,"RenderState");SLOT(DEV,58,"GetRenderState");
M(A(6))=DEV;RET(0,7);
}
static U vp[6];
if(IS("TestCooperativeLevel"))RET(0,1);
if(IS("TextureMem"))RET(SIZE-hp,1);
if(IS("GetD3D")&&ok(A(1),4)){M(A(1))=D3;RET(0,2);}
if(IS("Device.GetCaps")&&ok(A(1),304)){
U p=A(1);for(U j=0;j<304;j++)ram[p+j]=0;
M(p)=1;M(p+88)=4096;M(p+92)=4096;M(p+180)=256;M(p+56)=0x200;M(p+144)=0x100200f;M(p+148)=M(p+152)=2;RET(0,2);
}
if(IS("Device.Display")&&ok(A(2),16)){U p=A(2);M(p)=width;M(p+4)=height;M(p+8)=60;M(p+12)=22;RET(0,3);}
if(IS("Creation")&&ok(A(1),16)){U p=A(1);M(p)=0;M(p+4)=1;M(p+8)=0x60000;M(p+12)=32;RET(0,2);}
if(IS("Viewport")&&ok(A(1),24)){memcpy(vp,ram+A(1),24);RET(0,2);}
if(IS("GetViewport")&&ok(A(1),24)){
if(!vp[2]){vp[2]=width;vp[3]=height;vp[5]=0x3f800000;}
memcpy(ram+A(1),vp,24);RET(0,2);
}
if(IS("RenderState")&&A(1)<256){states[A(1)]=A(2);RET(0,3);}
if(IS("GetRenderState")&&A(1)<256&&ok(A(2),4)){M(A(2))=states[A(1)];RET(0,3);}
if(IS("Clear")){if((A(3)&2)&&drawframe)for(U i=0;i<width*height;i++)zbuffer[i]=1;if(A(3)&1)for(int i=0;i<width*height;i++)pixels[i]=A(4);RET(0,7);}
if(IS("BeginScene")){scene=1;RET(0,1);}
if(IS("EndScene")){scene=0;RET(0,1);}
if(IS("SetFVF")){fvf=A(1);RET(0,2);}
if(IS("DrawPrimitiveUP")){
if(!scene||fvf!=68||A(1)!=4||A(4)!=20||A(2)>256||!ok(A(3),60*A(2)))RET(0x8876086c,5);
for(U j=0;j<A(2);j++){float *p=(float*)(ram+A(3)+j*60);triangle(p,p+5,p+10);}
RET(0,5);
}
if(IS("Present")){
lastframe=steps;
if(!drawframe){frames++;now+=frames<=400?120:33;drawframe=frames%12==0||(frames>=904&&frames<947)||frames%5==0;RET(0,5);}
syscall(600L,0L);
int game=ram[0x40000]=='g';
puts(game?" ASTRA / gta_sa.exe     D3D9 Present      P: pause    Q: stop":" ASTRA / PE32     Direct3D 9   |   DrawPrimitiveUP   |   Press a key to return");
presentPixels();long key=game?syscall(604L):syscall(601L);
if(game){pollmouse();if(keycode>65535&&key>0&&vk(key)!=(keycode&65535)&&key!=113){releaseAt=frames;key=0;}if(key==13||key==10)click();}
if(game&&key==112)key=syscall(601L);
if(!game||key==113)syscall(600L,0L);
if(game){
now+=frames<400?120:33;frames++;drawframe=frames%12==0||(frames>=904&&frames<947)||frames%5==0;if(!key&&frames>=releaseAt)held=0;
if(key>0){
keycode=held=vk(key);
U walk=held=='W'||held=='S'||held=='A'||held=='D'||(held>=37&&held<=40);
releaseAt=frames+((frames>1450&&walk)?14:1);until=steps+2000;
scan=keyscan(keycode);
}
if(key==256)keycode=38;if(key==512)keycode=40;if(key==768)keycode=39;if(key==1024)keycode=37;
}
if(game&&(key==113||key==81)){puts("Stopped by user");return 0;}
RET(0,5);
}
if(IS("GetVersionExA")&&ok(A(0),148)){
U p=A(0);M(p+4)=5;M(p+8)=1;M(p+12)=2600;M(p+16)=2;ram[p+20]=0;RET(1,1);
}
if(IS("GetModuleHandleA")&&!A(0))RET(base,1);
if(IS("GetCurrentProcess"))RET(~0U,0);
if(IS("GetCurrentThread"))RET(~1U,0);
if(IS("GetCurrentProcessId")||IS("GetCurrentThreadId"))RET(1,0);
if(IS("GetCommandLineA"))RET(0x40000,0);
if(IS("GetStartupInfoA")&&ok(A(0),68)){M(A(0))=68;RET(0,1);}
if(IS("GetProcessHeap"))RET(1,0);
if(IS("HeapCreate"))RET(1,3);
if(IS("HeapAlloc"))RET(heapalloc(A(2)),3);
if(IS("HeapSize")&&A(2)>=16&&A(2)<hp)RET(M(A(2)-16),3);
if(IS("HeapFree"))RET(heapfree(A(2)),3);
if(IS("HeapReAlloc")&&A(2)>=16&&A(2)<hp){
U p=heapalloc(A(3)),n=M(A(2)-16);if(n>A(3))n=A(3);
if(p&&ok(A(2),n)){memcpy(ram+p,ram+A(2),n);heapfree(A(2));}RET(p,4);
}
if(IS("GetLastError"))RET(err,0);
if(IS("SetLastError")){err=A(0);RET(0,1);}
if(IS("TlsAlloc"))RET(ntls<128?ntls++:~0U,0);
if(IS("TlsSetValue")&&A(0)<128){tls[A(0)]=A(1);RET(1,2);}
if(IS("TlsGetValue")&&A(0)<128){err=0;RET(tls[A(0)],1);}
if(IS("TlsFree")&&A(0)<128){tls[A(0)]=0;RET(1,1);}
if(IS("InitializeCriticalSection")||IS("DeleteCriticalSection")||IS("EnterCriticalSection")||IS("LeaveCriticalSection"))RET(0,1);
if(IS("GetStdHandle"))RET(A(0)+14,1);
if(IS("GetFileType"))RET(A(0)>=100&&A(0)<196?1:2,1);
if(IS("SetHandleCount"))RET(A(0),1);
if(IS("GetEnvironmentStringsW")||IS("GetEnvironmentStrings"))RET(0x41000,0);
if(IS("FreeEnvironmentStringsW")||IS("FreeEnvironmentStringsA"))RET(1,1);
if(IS("ExitProcess")||IS("return")){printf("Program exit %u, %u calls, %u Present calls\n",IS("return")?regs[0]:A(0),steps,frames);return 0;}
printf("Stopped at unsupported API: %s  caller=%x  calls=%u\n",name,args[0],steps);
return 0;
}
int main(int argc,char **argv){
char *file=argc>1?argv[1]:"gta_sa.exe";
if(discCheck())return 1;
if(!strcmp(file,"check"))return 0;
if(strcmp(file,"gta_sa.exe"))return 1;
if(!world()||!load(file)){puts("PE load failed");return 1;}
while(++steps-lastframe<6000000){
long trap=syscall(602L,regs,ram,(long)cur);
U ip=regs[8]; if(trap!=6&&ok(regs[4],16))printf("Return %x / %x / %x\n",M(regs[4]),M(regs[4]+4),M(regs[4]+8));
if(trap!=6||ip<GATE||ip>=GATE+4*gates||(ip&3)||!ok(regs[4],64)){
printf("Stopped: x86 exception %ld  EIP=%x  ESP=%x  API calls=%u\n",trap,ip,regs[4],steps-1);
return 1;
}
char *name=names[(ip-GATE)/4];U *args=(U*)(ram+regs[4]);
if(!frames&&steps%1000000==0)printf("Calls %u, frames %u, %s\n",steps,frames,name);
int r=threadapi(name,args);
if(r<0)r=soundapi(name,args); if(r<0)r=primitive(name,args); if(r<0)r=resourceapi(name,args); if(r<0)r=movie(name,args); if(r<0)r=drawapi(name,args); if(r<0)r=api(name,args);
if(!r||!schedule())return 0;
}
printf("No new frame in 6M calls, frames=%u\n",frames);return 1;
}
