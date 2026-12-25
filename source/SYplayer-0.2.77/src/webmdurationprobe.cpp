#include "webmdurationprobe.h"
#include <QByteArray>
#include <QFile>
#include <QThread>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace WebmDurationProbe {
namespace {
constexpr quint32 kSegment=0x18538067, kInfo=0x1549A966, kTracks=0x1654AE6B;
constexpr quint32 kSeekHead=0x114D9B74, kCues=0x1C53BB6B, kCluster=0x1F43B675;
constexpr qsizetype kMaxHeaderBytes=2*1024*1024;
constexpr quint64 kMaxCueBytes=4ull*1024ull*1024ull;
constexpr quint64 kMaxClusterBytes=32ull*1024ull*1024ull;
struct Element{quint64 id=0;qsizetype data=0;qsizetype end=0;};
struct Header{qsizetype segmentData=0;quint64 scaleNs=1000000,videoTrack=0,defaultDurationNs=0,cuesPosition=0;double segmentDurationSeconds=0.0;bool hasCues=false;};

bool vint(const QByteArray& b,qsizetype& p,qsizetype lim,quint64* v,bool keep,int maxLen=8){
 if(!v||p<0||p>=lim||lim>b.size())return false;
 quint8 first=static_cast<quint8>(b.at(p)),mask=0x80;int n=1;
 while(n<=8&&(first&mask)==0){mask>>=1;++n;}
 if(n>maxLen||p+n>lim)return false;
 quint64 x=keep?first:static_cast<quint64>(first&(mask-1));
 for(int i=1;i<n;++i)x=(x<<8)|static_cast<quint8>(b.at(p+i));
 p+=n;*v=x;return true;
}
bool next(const QByteArray& b,qsizetype& p,qsizetype lim,Element* e){
 if(!e)return false;quint64 id=0,size=0;if(!vint(b,p,lim,&id,true,4))return false;
 qsizetype sizeStart=p;if(!vint(b,p,lim,&size,false,8))return false;
 int n=static_cast<int>(p-sizeStart);quint64 unknown=(quint64(1)<<(7*n))-1;
 e->id=id;e->data=p;e->end=(size==unknown||size>static_cast<quint64>(lim-p))?lim:p+static_cast<qsizetype>(size);
 if(e->end<p)return false;p=e->end;return true;
}
bool uintValue(const QByteArray& b,qsizetype s,qsizetype e,quint64* v){
 if(!v||s<0||e<=s||e>b.size()||e-s>8)return false;quint64 x=0;
 for(qsizetype i=s;i<e;++i)x=(x<<8)|static_cast<quint8>(b.at(i));*v=x;return true;
}
bool floatValue(const QByteArray& b,const Element& e,double* value){
 const qsizetype n=e.end-e.data;
 if(!value||(n!=4&&n!=8))return false;
 quint64 bits=0;if(!uintValue(b,e.data,e.end,&bits))return false;
 if(n==4){quint32 raw=static_cast<quint32>(bits);float f=0.0f;std::memcpy(&f,&raw,sizeof(f));*value=static_cast<double>(f);}
 else std::memcpy(value,&bits,sizeof(bits));
 return std::isfinite(*value);
}
void readInfo(const QByteArray& b,const Element& e,Header* h){
 qsizetype p=e.data;double durationUnits=0.0;
 while(p<e.end){Element c;qsizetype old=p;if(!next(b,p,e.end,&c)||p<=old)break;
  if(c.id==0x2AD7B1){quint64 scale=0;if(uintValue(b,c.data,c.end,&scale)&&scale)h->scaleNs=scale;}
  else if(c.id==0x4489){floatValue(b,c,&durationUnits);}
 }
 if(std::isfinite(durationUnits)&&durationUnits>0.0){
  const long double seconds=static_cast<long double>(durationUnits)*h->scaleNs/1000000000.0L;
  if(std::isfinite(static_cast<double>(seconds))&&seconds>0.0L)
   h->segmentDurationSeconds=static_cast<double>(seconds);
 }
}
void readTrack(const QByteArray& b,const Element& e,Header* h){
 qsizetype p=e.data;quint64 number=0,type=0,def=0;
 while(p<e.end){Element c;qsizetype old=p;if(!next(b,p,e.end,&c)||p<=old)break;
  if(c.id==0xD7)uintValue(b,c.data,c.end,&number);
  else if(c.id==0x83)uintValue(b,c.data,c.end,&type);
  else if(c.id==0x23E383)uintValue(b,c.data,c.end,&def);
 }
 if(type==1&&number&&!h->videoTrack){h->videoTrack=number;h->defaultDurationNs=def;}
}
void readTracks(const QByteArray& b,const Element& e,Header* h){
 qsizetype p=e.data;while(p<e.end){Element c;qsizetype old=p;if(!next(b,p,e.end,&c)||p<=old)break;if(c.id==0xAE)readTrack(b,c,h);}
}
void readSeekHead(const QByteArray& b,const Element& e,Header* h){
 qsizetype p=e.data;while(p<e.end){Element s;qsizetype old=p;if(!next(b,p,e.end,&s)||p<=old)break;if(s.id!=0x4DBB)continue;
  qsizetype q=s.data;quint64 id=0,pos=0;while(q<s.end){Element c;qsizetype prev=q;if(!next(b,q,s.end,&c)||q<=prev)break;if(c.id==0x53AB)uintValue(b,c.data,c.end,&id);else if(c.id==0x53AC)uintValue(b,c.data,c.end,&pos);}
  if(id==kCues&&pos){h->cuesPosition=pos;h->hasCues=true;}
 }
}
bool header(const QByteArray& b,Header* h){
 qsizetype p=0;bool segment=false;while(p<b.size()){Element e;qsizetype old=p;if(!next(b,p,b.size(),&e)||p<=old)return false;if(e.id==kSegment){h->segmentData=e.data;p=e.data;segment=true;break;}}
 if(!segment)return false;
 while(p<b.size()&&p<kMaxHeaderBytes){Element e;qsizetype old=p;if(!next(b,p,b.size(),&e)||p<=old)break;
  if(e.id==kCluster)break;if(e.id==kInfo)readInfo(b,e,h);else if(e.id==kTracks)readTracks(b,e,h);
  else if(e.id==kSeekHead)readSeekHead(b,e,h);else if(e.id==kCues){h->cuesPosition=static_cast<quint64>(old-h->segmentData);h->hasCues=true;}
  if(h->videoTrack&&h->hasCues)break;
 }
 return h->videoTrack!=0;
}
bool lastCue(const QByteArray& b,quint64 videoTrack,quint64* cluster){
 qsizetype p=0;Element cues;if(!next(b,p,b.size(),&cues)||cues.id!=kCues)return false;
 quint64 bestTime=0,bestPos=0;qsizetype q=cues.data;
 while(q<cues.end){Element point;qsizetype old=q;if(!next(b,q,cues.end,&point)||q<=old)break;if(point.id!=0xBB)continue;
  quint64 t=0,candidate=0;bool found=false;qsizetype z=point.data;
  while(z<point.end){Element part;qsizetype prev=z;if(!next(b,z,point.end,&part)||z<=prev)break;
   if(part.id==0xB3)uintValue(b,part.data,part.end,&t);
   else if(part.id==0xB7){qsizetype x=part.data;quint64 track=0,pos=0;while(x<part.end){Element f;qsizetype fb=x;if(!next(b,x,part.end,&f)||x<=fb)break;if(f.id==0xF7)uintValue(b,f.data,f.end,&track);else if(f.id==0xF1)uintValue(b,f.data,f.end,&pos);}if(track==videoTrack&&pos){candidate=pos;found=true;}}
  }
  if(found&&(!bestPos||t>=bestTime)){bestTime=t;bestPos=candidate;}
 }
 if(!bestPos)return false;*cluster=bestPos;return true;
}
struct BlockTime{bool valid=false;long double start=0,end=0;};
BlockTime blockTime(const QByteArray& b,const Element& e,const Header& h,quint64 clusterTc,quint64 blockDur){
 BlockTime r;qsizetype p=e.data;quint64 track=0;if(!vint(b,p,e.end,&track,false,8)||p+3>e.end||track!=h.videoTrack)return r;
 quint16 raw=(static_cast<quint16>(static_cast<quint8>(b.at(p)))<<8)|static_cast<quint8>(b.at(p+1));
 qint16 rel=static_cast<qint16>(raw);quint8 flags=static_cast<quint8>(b.at(p+2));p+=3;
 int frames=1;if(((flags>>1)&3)!=0){if(p>=e.end)return r;frames=static_cast<int>(static_cast<quint8>(b.at(p)))+1;}
 qint64 ticks=static_cast<qint64>(clusterTc)+rel;if(ticks<0)return r;
 r.start=static_cast<long double>(ticks)*h.scaleNs;r.end=r.start;
 if(blockDur)r.end+=static_cast<long double>(blockDur)*h.scaleNs;else if(h.defaultDurationNs)r.end+=static_cast<long double>(h.defaultDurationNs)*frames;
 r.valid=true;return r;
}
double clusterDuration(const QByteArray& b,qsizetype offset,const Header& h){
 if(offset<0||offset>=b.size())return 0;qsizetype p=offset;Element cl;if(!next(b,p,b.size(),&cl)||cl.id!=kCluster)return 0;
 QVector<Element> blocks;quint64 tc=0;p=cl.data;
 while(p<cl.end){Element c;qsizetype old=p;if(!next(b,p,cl.end,&c)||p<=old)break;if(c.id==0xE7)uintValue(b,c.data,c.end,&tc);else if(c.id==0xA3||c.id==0xA0)blocks.push_back(c);}
 long double best=0;QVector<long double> starts;
 for(const Element& c:blocks){
  if(c.id==0xA3){auto t=blockTime(b,c,h,tc,0);if(t.valid){best=std::max(best,t.end);starts.push_back(t.start);}}
  else{qsizetype q=c.data;Element block;bool have=false;quint64 dur=0;while(q<c.end){Element f;qsizetype old=q;if(!next(b,q,c.end,&f)||q<=old)break;if(f.id==0xA1){block=f;have=true;}else if(f.id==0x9B)uintValue(b,f.data,f.end,&dur);}if(have){auto t=blockTime(b,block,h,tc,dur);if(t.valid){best=std::max(best,t.end);starts.push_back(t.start);}}}
 }
 if(best<=0&&starts.size()>=2){auto last=starts.back(),prev=starts[starts.size()-2];if(last>prev)best=last+(last-prev);}
 if(best<=0)return 0;long double sec=best/1000000000.0L;if(!std::isfinite(static_cast<double>(sec))||sec>1.0e8L)return 0;return static_cast<double>(sec);
}
double scanTail(const QByteArray& b,const Header& h){
 QByteArray marker=QByteArray::fromHex("1f43b675");qsizetype before=b.size();double best=0;int tries=0;
 while(before>0&&tries++<256){qsizetype pos=b.lastIndexOf(marker,before-1);if(pos<0)break;best=std::max(best,clusterDuration(b,pos,h));before=pos;}
 return best;
}
} // namespace

double probeFile(const QString& path){
 try{
  QFile f(path);if(!f.open(QIODevice::ReadOnly))return 0;const qint64 size=f.size();if(size<64)return 0;
  Header h;if(!header(f.read(kMaxHeaderBytes),&h))return 0;
  if(h.hasCues&&h.cuesPosition){quint64 cuesOffset=static_cast<quint64>(h.segmentData)+h.cuesPosition;
   if(cuesOffset<static_cast<quint64>(size)&&f.seek(static_cast<qint64>(cuesOffset))){quint64 clusterPos=0;QByteArray cueBytes=f.read(static_cast<qint64>(kMaxCueBytes));if(lastCue(cueBytes,h.videoTrack,&clusterPos)){
    quint64 absolute=static_cast<quint64>(h.segmentData)+clusterPos;if(absolute<static_cast<quint64>(size)&&f.seek(static_cast<qint64>(absolute))){double d=clusterDuration(f.read(static_cast<qint64>(kMaxClusterBytes)),0,h);if(d>0)return std::max(d,h.segmentDurationSeconds);}}
   }}
  qint64 tailStart=std::max<qint64>(0,size-static_cast<qint64>(kMaxClusterBytes));if(!f.seek(tailStart))return 0;
  const double tailDuration=scanTail(f.read(static_cast<qint64>(kMaxClusterBytes)),h);
  if(tailDuration>0.0)return std::max(tailDuration,h.segmentDurationSeconds);
  return 0.0;
 }catch(...){return 0;}
}
QFuture<double> probeAsync(const QString& path){
 static QThreadPool pool;
 static const bool configured=[] {pool.setMaxThreadCount(1);pool.setThreadPriority(QThread::LowPriority);pool.setExpiryTimeout(10000);return true;}();
 Q_UNUSED(configured);
 return QtConcurrent::run(&pool,[path]{return probeFile(path);});
}
} // namespace WebmDurationProbe
