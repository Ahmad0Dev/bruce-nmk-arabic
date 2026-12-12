#include "arabic.h"
#include <stdio.h>
#include <string.h>
#include <vector>
int main(int argc,char**argv){
  const int W=320; std::vector<const char*> lines; char buf[100][512]; int n=0;
  while(n<100 && fgets(buf[n],512,stdin)){ buf[n][strcspn(buf[n],"\n")]=0; lines.push_back(buf[n]); n++; }
  int H=n*20+4; std::vector<uint8_t> img(W*H,0);
  for(int i=0;i<n;i++){ uint16_t vis[AR_MAX_CP]; size_t m=arPrepare(lines[i],vis,AR_MAX_CP); int w=arWidth(vis,m);
    static uint8_t cov[W*AR_LINE_H]; memset(cov,0,sizeof cov); arRender(vis,m,cov,W,AR_LINE_H,W-4-w);
    for(int y=0;y<AR_LINE_H;y++) for(int x=0;x<W;x++) img[(i*20+2+y)*W+x]=cov[y*W+x]*17; }
  FILE*f=fopen(argv[1],"wb"); fprintf(f,"P5\n%d %d\n255\n",W,H); fwrite(img.data(),1,img.size(),f); fclose(f); return 0; }
