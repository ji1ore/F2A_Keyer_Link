#include <stdio.h>
#include <string.h>
#include <stdint.h>
// uac_mic.c の uac_pack() を取り出して試す (gcc -I/tmp で /tmp/pack.c を使う)
#include "pack.c"
int main(void){
  int16_t in[49], out[48]; int fails=0;
  for(int i=0;i<49;i++) in[i]=(int16_t)(i*10);
  uac_pack(in,48,out,48); for(int i=0;i<48;i++) if(out[i]!=i*10) fails++;
  uac_pack(in,49,out,48);
  for(int i=0;i<48;i++){ int exp = i<24? i*10 : (i==24? (240+250)/2 : (i+1)*10); if(out[i]!=exp){printf("drop %d got %d exp %d\n",i,out[i],exp);fails++;} }
  uac_pack(in,47,out,48);
  for(int i=0;i<48;i++){ int exp = i<=23? i*10 : (i==24? 230 : (i-1)*10); if(out[i]!=exp){printf("dup %d got %d exp %d\n",i,out[i],exp);fails++;} }
  printf(fails? "FAIL %d\n":"ALL PASSED\n",fails); return fails;
}
