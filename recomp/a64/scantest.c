#include <stdio.h>
#include <stdlib.h>
#include "xl.h"
static void load(const char *p, XlSet *s){FILE*f=fopen(p,"r");unsigned v;s->n=0;s->cap=1<<17;s->v=malloc(s->cap*4);while(fscanf(f,"%x",&v)==1)s->v[s->n++]=v;fclose(f);xl_set_sort(s);}
static void cmp(const char*nm,XlSet*a,XlSet*b){int x=0,y=0;for(int i=0;i<a->n;i++)if(!xl_set_has(b,a->v[i])){if(x<10)printf("%s só C: %x\n",nm,a->v[i]);x++;}
 for(int i=0;i<b->n;i++)if(!xl_set_has(a,b->v[i])){if(y<10)printf("%s só py: %x\n",nm,b->v[i]);y++;}printf("%s: C %d py %d, só C %d, só py %d\n",nm,a->n,b->n,x,y);}
int main(int c,char**v){XlImage im;uint8_t*al;int r=xl_pe_load(v[1],&im,&al);printf("pe %d nsec %d nexp %d entry %x\n",r,im.nsec,im.nexp,im.entry);
 XlSet angr,fs,ro,pf,pr;load(v[2],&angr);xl_scan(&im,&angr,&fs,&ro);load(v[3],&pf);cmp("fset",&fs,&pf);
 if(c>4){load(v[4],&pr);cmp("roots",&ro,&pr);}return 0;}
