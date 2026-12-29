// IMA ADPCM encoder for the DS (low nibble first). GPL-3.0-or-later.
// ima_raw: start predictor 0, index 0 (HDKA format 1). ima_ds: 4-byte header (first sample, index) for the DS sound channels.
#include <stdint.h>
static const int T[89]={7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static const int I[8]={-1,-1,-1,-1,2,4,6,8};
static int enc(int s,int*p,int*x){int st=T[*x],d=s-*p,n=0;if(d<0){n=8;d=-d;}int q=st>>3;if(d>=st){n|=4;d-=st;q+=st;}if(d>=st>>1){n|=2;d-=st>>1;q+=st>>1;}if(d>=st>>2){n|=1;q+=st>>2;}
 *p+=n&8?-q:q;if(*p>32767)*p=32767;if(*p<-32768)*p=-32768;*x+=I[n&7];if(*x<0)*x=0;if(*x>88)*x=88;return n;}
int ima_raw(const int16_t*s,int n,uint8_t*o){int p=0,x=0;for(int i=0;i<n;i+=2){int a=enc(s[i],&p,&x),b=i+1<n?enc(s[i+1],&p,&x):0;o[i/2]=a|b<<4;}return(n+1)/2;}
int ima_ds(const int16_t*s,int n,uint8_t*o){int p=n?s[0]:0,x=0;if(n>1){int d=s[1]-s[0];if(d<0)d=-d;while(x<88&&T[x]<d)x++;}o[0]=p&255;o[1]=p>>8;o[2]=x;o[3]=0;int k=4;for(int i=0;i<n;i+=2){int a=enc(s[i],&p,&x),b=i+1<n?enc(s[i+1],&p,&x):0;o[k++]=a|b<<4;}while(k&3)o[k++]=0;return k;}
