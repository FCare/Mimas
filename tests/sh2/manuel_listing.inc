/* Listing C des instructions, tel qu'imprimé dans le manuel de programmation SH-1/SH-2 de
   Hitachi (« SuperH RISC Engine SH-1/SH-2 Programming Manual », 3 septembre 1996, section 6,
   rubriques « Operation »). Extrait du texte du PDF, puis rendu compilable. C'est ce listing
   qui sert de modèle de référence au banc ; il est inclus par sh2ref.c, qui fournit les
   ressources que le manuel décrit en 6.1 (R, SR, GBR, VBR, MACH, MACL, PR, PC, M, Q, S, T,
   Read_*, Write_*, Delay_Slot).

   Rien n'est changé au comportement imprimé, sauf ce qui suit.

   Mise en forme :
   - « static void » devant chaque fonction, indentation refaite ;
   - la fonction MACL est renommée MACL_ (elle porte le nom du registre MACL) ;
   - le manuel suppose des « long » de 32 bits : sh2ref.c compile ce fichier avec long = int.

   Lignes du SH-1 retirées (le manuel les marque « For SH-1 CPU, not needed for SH-2 CPU ») :
   - LDSMACH, LDSMMACH, STSMACH, STSMMACH, MACW (S = 0) : extension de signe de MACH sur 10 bits ;
   - MACW (S = 1) : « if (src==0 || src==2) MACH|=0x00000001; ». Le texte de la même
     rubrique dit pourtant que le bit 0 de MACH est mis à 1 au dépassement ; Francois a
     tranché (4 décembre 2026) : on suit le listing, cette mise à 1 est réservée au SH-1.

   Fautes d'impression corrigées :
   - ADDV : « s rc » ; MOVWS4 : « Wr ite_Word » ; RTE : « unsigned l ong » (espaces en trop) ;
   - AND, DMULS, DMULU, MACL : point-virgule manquant (« R[n]&=R[m] », « Res2=0 », « Res2+=MACH ») ;
   - CMPIM : « (long i) » pour « (long)i » ;
   - MACL : variable déclarée « templ » mais utilisée « temp1 » ; « fnLm » pour « fnLmL » ;
   - MACW : parenthèse manquante dans « if ((long)tempm>=0 { » ;
   - CMPSTR : les trois lignes « HH=(temp>>12).. ; HH=(temp>>8).. ; HH=(temp>>4).. » sont
     remplacées par HH, HL, LH = octets 3, 2, 1 de temp, comme l'exige le texte (« when a
     byte in Rn equals a byte in Rm ») et les variables déclarées ;
   - tirets typographiques remplacés par le signe moins.

   Listing corrigé d'après le texte de la rubrique :
   - BRAF, BSRF : « PC+=R[m]; » devient « PC+=R[m]+4; ». Le texte dit « Rm + PC → PC » avec
     « PC is the start address of the second instruction after this instruction », et
     l'exemple charge dans Rm la distance entre la destination et cette adresse. Toutes les
     autres fonctions de branchement du listing (BRA, BSR, BF, BT, JMP, JSR, RTS, RTE, TRAPA)
     ajoutent ce 4 ; il manque ici.

   Laissé tel quel bien que faux : la branche S = 1 de MACL, qui ne tient pas compte du signe
   de l'accumulateur et contredit le texte de la rubrique (saturation entre
   H'FFFF800000000000 et H'00007FFFFFFFFFFF). sh2ref.c applique le texte à sa place. */

static void ADD(long m,long n) /* ADD Rm,Rn */
{
  R[n]+=R[m];
  PC+=2;
}

static void ADDI(long i,long n) /* ADD #imm,Rn */
{
  if ((i&0x80)==0) R[n]+=(0x000000FF & (long)i);
  else R[n]+=(0xFFFFFF00 | (long)i);
  PC+=2;
}

static void ADDC(long m,long n) /* ADDC Rm,Rn */
{
  unsigned long tmp0,tmp1;
  tmp1=R[n]+R[m];
  tmp0=R[n];
  R[n]=tmp1+T;
  if (tmp0>tmp1) T=1;
  else T=0;
  if (tmp1>R[n]) T=1;
  PC+=2;
}

static void ADDV(long m,long n) /*ADDV Rm,Rn */
{
  long dest,src,ans;
  if ((long)R[n]>=0) dest=0;
  else dest=1;
  if ((long)R[m]>=0) src=0;
  else src=1;
  src+=dest;
  R[n]+=R[m];
  if ((long)R[n]>=0) ans=0;
  else ans=1;
  ans+=dest;
  if (src==0 || src==2) {
    if (ans==1) T=1;
    else T=0;
  }
  else T=0;
  PC+=2;
}

static void AND(long m,long n) /* AND Rm,Rn */
{
  R[n]&=R[m];
  PC+=2;
}

static void ANDI(long i) /* AND #imm,R0 */
{
  R[0]&=(0x000000FF & (long)i);
  PC+=2;
}

static void ANDM(long i) /* AND.B #imm,@(R0,GBR) */
{
  long temp;
  temp=(long)Read_Byte(GBR+R[0]);
  temp&=(0x000000FF & (long)i);
  Write_Byte(GBR+R[0],temp);
  PC+=2;
}

static void BF(long d) /* BF disp */
{
  long disp;
  if ((d&0x80)==0) disp=(0x000000FF & (long)d);
  else disp=(0xFFFFFF00 | (long)d);
  if (T==0) PC=PC+(disp<<1)+4;
  else PC+=2;
}

static void BFS(long d) /* BFS disp */
{
  long disp;
  unsigned long temp;
  temp=PC;
  if ((d&0x80)==0) disp=(0x000000FF & (long)d);
  else disp=(0xFFFFFF00 | (long)d);
  if (T==0) {
    PC=PC+(disp<<1)+4;
    Delay_Slot(temp+2);
  }
  else PC+=2;
}

static void BRA(long d) /* BRA disp */
{
  unsigned long temp;
  long disp;
  if ((d&0x800)==0) disp=(0x00000FFF & d);
  else disp=(0xFFFFF000 | d);
  temp=PC;
  PC=PC+(disp<<1)+4;
  Delay_Slot(temp+2);
}

static void BRAF(long m) /* BRAF Rm */
{
  unsigned long temp;
  temp=PC;
  PC+=R[m]+4;
  Delay_Slot(temp+2);
}

static void BSR(long d) /* BSR disp */
{
  long disp;
  if ((d&0x800)==0) disp=(0x00000FFF & d);
  else disp=(0xFFFFF000 | d);
  PR=PC;
  PC=PC+(disp<<1)+4;
  Delay_Slot(PR+2);
}

static void BSRF(long m) /* BSRF Rm */
{
  PR=PC;
  PC+=R[m]+4;
  Delay_Slot(PR+2);
}

static void BT(long d) /* BT disp */
{
  long disp;
  if ((d&0x80)==0) disp=(0x000000FF & (long)d);
  else disp=(0xFFFFFF00 | (long)d);
  if (T==1) PC=PC+(disp<<1)+4;
  else PC+=2;
}

static void BTS(long d) /* BTS disp */
{
  long disp;
  unsigned long temp;
  temp=PC;
  if ((d&0x80)==0) disp=(0x000000FF & (long)d);
  else disp=(0xFFFFFF00 | (long)d);
  if (T==1) {
    PC=PC+(disp<<1)+4;
    Delay_Slot(temp+2);
  }
  else PC+=2;
}

static void CLRMAC(void) /* CLRMAC */
{
  MACH=0;
  MACL=0;
  PC+=2;
}

static void CLRT(void) /* CLRT */
{
  T=0;
  PC+=2;
}

static void CMPEQ(long m,long n) /* CMP_EQ Rm,Rn */
{
  if (R[n]==R[m]) T=1;
  else T=0;
  PC+=2;
}

static void CMPGE(long m,long n) /* CMP_GE Rm,Rn */
{
  if ((long)R[n]>=(long)R[m]) T=1;
  else T=0;
  PC+=2;
}

static void CMPGT(long m,long n) /* CMP_GT Rm,Rn */
{
  if ((long)R[n]>(long)R[m]) T=1;
  else T=0;
  PC+=2;
}

static void CMPHI(long m,long n) /* CMP_HI Rm,Rn */
{
  if ((unsigned long)R[n]>(unsigned long)R[m]) T=1;
  else T=0;
  PC+=2;
}

static void CMPHS(long m,long n) /* CMP_HS Rm,Rn */
{
  if ((unsigned long)R[n]>=(unsigned long)R[m]) T=1;
  else T=0;
  PC+=2;
}

static void CMPPL(long n) /* CMP_PL Rn */
{
  if ((long)R[n]>0) T=1;
  else T=0;
  PC+=2;
}

static void CMPPZ(long n) /* CMP_PZ Rn */
{
  if ((long)R[n]>=0) T=1;
  else T=0;
  PC+=2;
}

static void CMPSTR(long m,long n) /* CMP_STR Rm,Rn */
{
  unsigned long temp;
  long HH,HL,LH,LL;
  temp=R[n]^R[m];
  HH=(temp>>24)&0x000000FF;
  HL=(temp>>16)&0x000000FF;
  LH=(temp>>8)&0x000000FF;
  LL=temp&0x000000FF;
  HH=HH&&HL&&LH&&LL;
  if (HH==0) T=1;
  else T=0;
  PC+=2;
}

static void CMPIM(long i) /* CMP_EQ #imm,R0 */
{
  long imm;
  if ((i&0x80)==0) imm=(0x000000FF & (long)i);
  else imm=(0xFFFFFF00 | (long)i);
  if (R[0]==imm) T=1;
  else T=0;
  PC+=2;
}

static void DIV0S(long m,long n) /* DIV0S Rm,Rn */
{
  if ((R[n]&0x80000000)==0) Q=0;
  else Q=1;
  if ((R[m]&0x80000000)==0) M=0;
  else M=1;
  T=!(M==Q);
  PC+=2;
}

static void DIV0U(void) /* DIV0U */
{
  M=Q=T=0;
  PC+=2;
}

static void DIV1(long m,long n) /* DIV1 Rm,Rn */
{
  unsigned long tmp0;
  unsigned char old_q,tmp1;
  old_q=Q;
  Q=(unsigned char)((0x80000000 & R[n])!=0);
  R[n]<<=1;
  R[n]|=(unsigned long)T;
  switch(old_q){
    case 0:switch(M){
      case 0:tmp0=R[n];
      R[n]-=R[m];
      tmp1=(R[n]>tmp0);
      switch(Q){
        case 0:Q=tmp1;
        break;
        case 1:Q=(unsigned char)(tmp1==0);
        break;
      }
      break;
      case 1:tmp0=R[n];
      R[n]+=R[m];
      tmp1=(R[n]<tmp0);
      switch(Q){
        case 0:Q=(unsigned char)(tmp1==0);
        break;
        case 1:Q=tmp1;
        break;
      }
      break;
    }
    break;
    case 1:switch(M){
      case 0:tmp0=R[n];
      R[n]+=R[m];
      tmp1=(R[n]<tmp0);
      switch(Q){
        case 0:Q=tmp1;
        break;
        case 1:Q=(unsigned char)(tmp1==0);
        break;
      }
      break;
      case 1:tmp0=R[n];
      R[n]-=R[m];
      tmp1=(R[n]>tmp0);
      switch(Q){
        case 0:Q=(unsigned char)(tmp1==0);
        break;
        case 1:Q=tmp1;
        break;
      }
      break;
    }
    break;
  }
  T=(Q==M);
  PC+=2;
}

static void DMULS(long m,long n) /* DMULS.L Rm,Rn */
{
  unsigned long RnL,RnH,RmL,RmH,Res0,Res1,Res2;
  unsigned long temp0,temp1,temp2,temp3;
  long tempm,tempn,fnLmL;
  tempn=(long)R[n];
  tempm=(long)R[m];
  if (tempn<0) tempn=0-tempn;
  if (tempm<0) tempm=0-tempm;
  if ((long)(R[n]^R[m])<0) fnLmL=-1;
  else fnLmL=0;
  temp1=(unsigned long)tempn;
  temp2=(unsigned long)tempm;
  RnL=temp1&0x0000FFFF;
  RnH=(temp1>>16)&0x0000FFFF;
  RmL=temp2&0x0000FFFF;
  RmH=(temp2>>16)&0x0000FFFF;
  temp0=RmL*RnL;
  temp1=RmH*RnL;
  temp2=RmL*RnH;
  temp3=RmH*RnH;
  Res2=0;
  Res1=temp1+temp2;
  if (Res1<temp1) Res2+=0x00010000;
  temp1=(Res1<<16)&0xFFFF0000;
  Res0=temp0+temp1;
  if (Res0<temp0) Res2++;
  Res2=Res2+((Res1>>16)&0x0000FFFF)+temp3;
  if (fnLmL<0) {
    Res2=~Res2;
    if (Res0==0)
    Res2++;
    else
    Res0=(~Res0)+1;
  }
  MACH=Res2;
  MACL=Res0;
  PC+=2;
}

static void DMULU(long m,long n) /* DMULU.L Rm,Rn */
{
  unsigned long RnL,RnH,RmL,RmH,Res0,Res1,Res2;
  unsigned long temp0,temp1,temp2,temp3;
  RnL=R[n]&0x0000FFFF;
  RnH=(R[n]>>16)&0x0000FFFF;
  RmL=R[m]&0x0000FFFF;
  RmH=(R[m]>>16)&0x0000FFFF;
  temp0=RmL*RnL;
  temp1=RmH*RnL;
  temp2=RmL*RnH;
  temp3=RmH*RnH;
  Res2=0;
  Res1=temp1+temp2;
  if (Res1<temp1) Res2+=0x00010000;
  temp1=(Res1<<16)&0xFFFF0000;
  Res0=temp0+temp1;
  if (Res0<temp0) Res2++;
  Res2=Res2+((Res1>>16)&0x0000FFFF)+temp3;
  MACH=Res2;
  MACL=Res0;
  PC+=2;
}

static void DT(long n) /* DT Rn */
{
  R[n]--;
  if (R[n]==0) T=1;
  else T=0;
  PC+=2;
}

static void EXTSB(long m,long n) /* EXTS.B Rm,Rn */
{
  R[n]=R[m];
  if ((R[m]&0x00000080)==0) R[n]&=0x000000FF;
  else R[n]|=0xFFFFFF00;
  PC+=2;
}

static void EXTSW(long m,long n) /* EXTS.W Rm,Rn */
{
  R[n]=R[m];
  if ((R[m]&0x00008000)==0) R[n]&=0x0000FFFF;
  else R[n]|=0xFFFF0000;
  PC+=2;
}

static void EXTUB(long m,long n) /* EXTU.B Rm,Rn */
{
  R[n]=R[m];
  R[n]&=0x000000FF;
  PC+=2;
}

static void EXTUW(long m,long n) /* EXTU.W Rm,Rn */
{
  R[n]=R[m];
  R[n]&=0x0000FFFF;
  PC+=2;
}

static void JMP(long m) /* JMP @Rm */
{
  unsigned long temp;
  temp=PC;
  PC=R[m]+4;
  Delay_Slot(temp+2);
}

static void JSR(long m) /* JSR @Rm */
{
  PR=PC;
  PC=R[m]+4;
  Delay_Slot(PR+2);
}

static void LDCSR(long m) /* LDC Rm,SR */
{
  SR=R[m]&0x000003F3;
  PC+=2;
}

static void LDCGBR(long m) /* LDC Rm,GBR */
{
  GBR=R[m];
  PC+=2;
}

static void LDCVBR(long m) /* LDC Rm,VBR */
{
  VBR=R[m];
  PC+=2;
}

static void LDCMSR(long m) /* LDC.L @Rm+,SR */
{
  SR=Read_Long(R[m])&0x000003F3;
  R[m]+=4;
  PC+=2;
}

static void LDCMGBR(long m) /* LDC.L @Rm+,GBR */
{
  GBR=Read_Long(R[m]);
  R[m]+=4;
  PC+=2;
}

static void LDCMVBR(long m) /* LDC.L @Rm+,VBR */
{
  VBR=Read_Long(R[m]);
  R[m]+=4;
  PC+=2;
}

static void LDSMACH(long m) /* LDS Rm,MACH */
{
  MACH=R[m];
  PC+=2;
}

static void LDSMACL(long m) /* LDS Rm,MACL */
{
  MACL=R[m];
  PC+=2;
}

static void LDSPR(long m) /* LDS Rm,PR */
{
  PR=R[m];
  PC+=2;
}

static void LDSMMACH(long m) /* LDS.L @Rm+,MACH */
{
  MACH=Read_Long(R[m]);
  R[m]+=4;
  PC+=2;
}

static void LDSMMACL(long m) /* LDS.L @Rm+,MACL */
{
  MACL=Read_Long(R[m]);
  R[m]+=4;
  PC+=2;
}

static void LDSMPR(long m) /* LDS.L @Rm+,PR */
{
  PR=Read_Long(R[m]);
  R[m]+=4;
  PC+=2;
}

static void MACL_(long m,long n) /* MAC.L @Rm+,@Rn+*/
{
  unsigned long RnL,RnH,RmL,RmH,Res0,Res1,Res2;
  unsigned long temp0,temp1,temp2,temp3;
  long tempm,tempn,fnLmL;
  tempn=(long)Read_Long(R[n]);
  R[n]+=4;
  tempm=(long)Read_Long(R[m]);
  R[m]+=4;
  if ((long)(tempn^tempm)<0) fnLmL=-1;
  else fnLmL=0;
  if (tempn<0) tempn=0-tempn;
  if (tempm<0) tempm=0-tempm;
  temp1=(unsigned long)tempn;
  temp2=(unsigned long)tempm;
  RnL=temp1&0x0000FFFF;
  RnH=(temp1>>16)&0x0000FFFF;
  RmL=temp2&0x0000FFFF;
  RmH=(temp2>>16)&0x0000FFFF;
  temp0=RmL*RnL;
  temp1=RmH*RnL;
  temp2=RmL*RnH;
  temp3=RmH*RnH;
  Res2=0;
  Res1=temp1+temp2;
  if (Res1<temp1) Res2+=0x00010000;
  temp1=(Res1<<16)&0xFFFF0000;
  Res0=temp0+temp1;
  if (Res0<temp0) Res2++;
  Res2=Res2+((Res1>>16)&0x0000FFFF)+temp3;
  if(fnLmL<0){
    Res2=~Res2;
    if (Res0==0) Res2++;
    else Res0=(~Res0)+1;
  }
  if(S==1){
    Res0=MACL+Res0;
    if (MACL>Res0) Res2++;
    Res2+=(MACH&0x0000FFFF);
    if(((long)Res2<0)&&(Res2<0xFFFF8000)){
      Res2=0x00008000;
      Res0=0x00000000;
    }
    if(((long)Res2>0)&&(Res2>0x00007FFF)){
      Res2=0x00007FFF;
      Res0=0xFFFFFFFF;
    };
    MACH=Res2;
    MACL=Res0;
  }
  else {
    Res0=MACL+Res0;
    if (MACL>Res0) Res2++;
    Res2+=MACH;
    MACH=Res2;
    MACL=Res0;
  }
  PC+=2;
}

static void MACW(long m,long n) /* MAC.W @Rm+,@Rn+*/
{
  long tempm,tempn,dest,src,ans;
  unsigned long templ;
  tempn=(long)Read_Word(R[n]);
  R[n]+=2;
  tempm=(long)Read_Word(R[m]);
  R[m]+=2;
  templ=MACL;
  tempm=((long)(short)tempn*(long)(short)tempm);
  if ((long)MACL>=0) dest=0;
  else dest=1;
  if ((long)tempm>=0) {
    src=0;
    tempn=0;
  }
  else {
    src=1;
    tempn=0xFFFFFFFF;
  }
  src+=dest;
  MACL+=tempm;
  if ((long)MACL>=0) ans=0;
  else ans=1;
  ans+=dest;
  if (S==1) {
    if (ans==1) {
      if (src==0) MACL=0x7FFFFFFF;
      if (src==2) MACL=0x80000000;
    }
  }
  else {
    MACH+=tempn;
    if (templ>MACL) MACH+=1;
  }
  PC+=2;
}

static void MOV(long m,long n) /* MOV Rm,Rn */
{
  R[n]=R[m];
  PC+=2;
}

static void MOVBS(long m,long n) /* MOV.B Rm,@Rn */
{
  Write_Byte(R[n],R[m]);
  PC+=2;
}

static void MOVWS(long m,long n) /* MOV.W Rm,@Rn */
{
  Write_Word(R[n],R[m]);
  PC+=2;
}

static void MOVLS(long m,long n) /* MOV.L Rm,@Rn */
{
  Write_Long(R[n],R[m]);
  PC+=2;
}

static void MOVBL(long m,long n) /* MOV.B @Rm,Rn */
{
  R[n]=(long)Read_Byte(R[m]);
  if ((R[n]&0x80)==0) R[n]&0x000000FF;
  else R[n]|=0xFFFFFF00;
  PC+=2;
}

static void MOVWL(long m,long n) /* MOV.W @Rm,Rn */
{
  R[n]=(long)Read_Word(R[m]);
  if ((R[n]&0x8000)==0) R[n]&0x0000FFFF;
  else R[n]|=0xFFFF0000;
  PC+=2;
}

static void MOVLL(long m,long n) /* MOV.L @Rm,Rn */
{
  R[n]=Read_Long(R[m]);
  PC+=2;
}

static void MOVBM(long m,long n) /* MOV.B Rm,@-Rn */
{
  Write_Byte(R[n]-1,R[m]);
  R[n]-=1;
  PC+=2;
}

static void MOVWM(long m,long n) /* MOV.W Rm,@-Rn */
{
  Write_Word(R[n]-2,R[m]);
  R[n]-=2;
  PC+=2;
}

static void MOVLM(long m,long n) /* MOV.L Rm,@-Rn */
{
  Write_Long(R[n]-4,R[m]);
  R[n]-=4;
  PC+=2;
}

static void MOVBP(long m,long n) /* MOV.B @Rm+,Rn */
{
  R[n]=(long)Read_Byte(R[m]);
  if ((R[n]&0x80)==0) R[n]&0x000000FF;
  else R[n]|=0xFFFFFF00;
  if (n!=m) R[m]+=1;
  PC+=2;
}

static void MOVWP(long m,long n) /* MOV.W @Rm+,Rn */
{
  R[n]=(long)Read_Word(R[m]);
  if ((R[n]&0x8000)==0) R[n]&0x0000FFFF;
  else R[n]|=0xFFFF0000;
  if (n!=m) R[m]+=2;
  PC+=2;
}

static void MOVLP(long m,long n) /* MOV.L @Rm+,Rn */
{
  R[n]=Read_Long(R[m]);
  if (n!=m) R[m]+=4;
  PC+=2;
}

static void MOVBS0(long m,long n) /* MOV.B Rm,@(R0,Rn) */
{
  Write_Byte(R[n]+R[0],R[m]);
  PC+=2;
}

static void MOVWS0(long m,long n) /* MOV.W Rm,@(R0,Rn) */
{
  Write_Word(R[n]+R[0],R[m]);
  PC+=2;
}

static void MOVLS0(long m,long n) /* MOV.L Rm,@(R0,Rn) */
{
  Write_Long(R[n]+R[0],R[m]);
  PC+=2;
}

static void MOVBL0(long m,long n) /* MOV.B @(R0,Rm),Rn */
{
  R[n]=(long)Read_Byte(R[m]+R[0]);
  if ((R[n]&0x80)==0) R[n]&0x000000FF;
  else R[n]|=0xFFFFFF00;
  PC+=2;
}

static void MOVWL0(long m,long n) /* MOV.W @(R0,Rm),Rn */
{
  R[n]=(long)Read_Word(R[m]+R[0]);
  if ((R[n]&0x8000)==0) R[n]&0x0000FFFF;
  else R[n]|=0xFFFF0000;
  PC+=2;
}

static void MOVLL0(long m,long n) /* MOV.L @(R0,Rm),Rn */
{
  R[n]=Read_Long(R[m]+R[0]);
  PC+=2;
}

static void MOVI(long i,long n) /* MOV #imm,Rn */
{
  if ((i&0x80)==0) R[n]=(0x000000FF & (long)i);
  else R[n]=(0xFFFFFF00 | (long)i);
  PC+=2;
}

static void MOVWI(long d,long n) /* MOV.W @(disp,PC),Rn */
{
  long disp;
  disp=(0x000000FF & (long)d);
  R[n]=(long)Read_Word(PC+(disp<<1));
  if ((R[n]&0x8000)==0) R[n]&=0x0000FFFF;
  else R[n]|=0xFFFF0000;
  PC+=2;
}

static void MOVLI(long d,long n) /* MOV.L @(disp,PC),Rn */
{
  long disp;
  disp=(0x000000FF & (long)d);
  R[n]=Read_Long((PC&0xFFFFFFFC)+(disp<<2));
  PC+=2;
}

static void MOVBLG(long d) /* MOV.B @(disp,GBR),R0 */
{
  long disp;
  disp=(0x000000FF & (long)d);
  R[0]=(long)Read_Byte(GBR+disp);
  if ((R[0]&0x80)==0) R[0]&=0x000000FF;
  else R[0]|=0xFFFFFF00;
  PC+=2;
}

static void MOVWLG(long d) /* MOV.W @(disp,GBR),R0 */
{
  long disp;
  disp=(0x000000FF & (long)d);
  R[0]=(long)Read_Word(GBR+(disp<<1));
  if ((R[0]&0x8000)==0) R[0]&=0x0000FFFF;
  else R[0]|=0xFFFF0000;
  PC+=2;
}

static void MOVLLG(long d) /* MOV.L @(disp,GBR),R0 */
{
  long disp;
  disp=(0x000000FF & (long)d);
  R[0]=Read_Long(GBR+(disp<<2));
  PC+=2;
}

static void MOVBSG(long d) /* MOV.B R0,@(disp,GBR) */
{
  long disp;
  disp=(0x000000FF & (long)d);
  Write_Byte(GBR+disp,R[0]);
  PC+=2;
}

static void MOVWSG(long d) /* MOV.W R0,@(disp,GBR) */
{
  long disp;
  disp=(0x000000FF & (long)d);
  Write_Word(GBR+(disp<<1),R[0]);
  PC+=2;
}

static void MOVLSG(long d) /* MOV.L R0,@(disp,GBR) */
{
  long disp;
  disp=(0x000000FF & (long)d);
  Write_Long(GBR+(disp<<2),R[0]);
  PC+=2;
}

static void MOVBS4(long d,long n) /* MOV.B R0,@(disp,Rn) */
{
  long disp;
  disp=(0x0000000F & (long)d);
  Write_Byte(R[n]+disp,R[0]);
  PC+=2;
}

static void MOVWS4(long d,long n) /* MOV.W R0,@(disp,Rn) */
{
  long disp;
  disp=(0x0000000F & (long)d);
  Write_Word(R[n]+(disp<<1),R[0]);
  PC+=2;
}

static void MOVLS4(long m,long d,long n) /* MOV.L Rm,@(disp,Rn) */
{
  long disp;
  disp=(0x0000000F & (long)d);
  Write_Long(R[n]+(disp<<2),R[m]);
  PC+=2;
}

static void MOVBL4(long m,long d) /* MOV.B @(disp,Rm),R0 */
{
  long disp;
  disp=(0x0000000F & (long)d);
  R[0]=Read_Byte(R[m]+disp);
  if ((R[0]&0x80)==0) R[0]&=0x000000FF;
  else R[0]|=0xFFFFFF00;
  PC+=2;
}

static void MOVWL4(long m,long d) /* MOV.W @(disp,Rm),R0 */
{
  long disp;
  disp=(0x0000000F & (long)d);
  R[0]=Read_Word(R[m]+(disp<<1));
  if ((R[0]&0x8000)==0) R[0]&=0x0000FFFF;
  else R[0]|=0xFFFF0000;
  PC+=2;
}

static void MOVLL4(long m,long d,long n) /* MOV.L @(disp,Rm),Rn */
{
  long disp;
  disp=(0x0000000F & (long)d);
  R[n]=Read_Long(R[m]+(disp<<2));
  PC+=2;
}

static void MOVA(long d) /* MOVA @(disp,PC),R0 */
{
  long disp;
  disp=(0x000000FF & (long)d);
  R[0]=(PC&0xFFFFFFFC)+(disp<<2);
  PC+=2;
}

static void MOVT(long n) /* MOVT Rn */
{
  R[n]=(0x00000001 & SR);
  PC+=2;
}

static void MULL(long m,long n) /* MUL.L Rm,Rn */
{
  MACL=R[n]*R[m];
  PC+=2;
}

static void MULS(long m,long n) /* MULS Rm,Rn */
{
  MACL=((long)(short)R[n]*(long)(short)R[m]);
  PC+=2;
}

static void MULU(long m,long n) /* MULU Rm,Rn */
{
  MACL=((unsigned long)(unsigned short)R[n]
  *(unsigned long)(unsigned short)R[m]);
  PC+=2;
}

static void NEG(long m,long n) /* NEG Rm,Rn */
{
  R[n]=0-R[m];
  PC+=2;
}

static void NEGC(long m,long n) /* NEGC Rm,Rn */
{
  unsigned long temp;
  temp=0-R[m];
  R[n]=temp-T;
  if (0<temp) T=1;
  else T=0;
  if (temp<R[n]) T=1;
  PC+=2;
}

static void NOP(void) /* NOP */
{
  PC+=2;
}

static void NOT(long m,long n) /* NOT Rm,Rn */
{
  R[n]=~R[m];
  PC+=2;
}

static void OR(long m,long n) /* OR Rm,Rn */
{
  R[n]|=R[m];
  PC+=2;
}

static void ORI(long i) /* OR #imm,R0 */
{
  R[0]|=(0x000000FF & (long)i);
  PC+=2;
}

static void ORM(long i) /* OR.B #imm,@(R0,GBR) */
{
  long temp;
  temp=(long)Read_Byte(GBR+R[0]);
  temp|=(0x000000FF & (long)i);
  Write_Byte(GBR+R[0],temp);
  PC+=2;
}

static void ROTCL(long n) /* ROTCL Rn */
{
  long temp;
  if ((R[n]&0x80000000)==0) temp=0;
  else temp=1;
  R[n]<<=1;
  if (T==1) R[n]|=0x00000001;
  else R[n]&=0xFFFFFFFE;
  if (temp==1) T=1;
  else T=0;
  PC+=2;
}

static void ROTCR(long n) /* ROTCR Rn */
{
  long temp;
  if ((R[n]&0x00000001)==0) temp=0;
  else temp=1;
  R[n]>>=1;
  if (T==1) R[n]|=0x80000000;
  else R[n]&=0x7FFFFFFF;
  if (temp==1) T=1;
  else T=0;
  PC+=2;
}

static void ROTL(long n) /* ROTL Rn */
{
  if ((R[n]&0x80000000)==0) T=0;
  else T=1;
  R[n]<<=1;
  if (T==1) R[n]|=0x00000001;
  else R[n]&=0xFFFFFFFE;
  PC+=2;
}

static void ROTR(long n) /* ROTR Rn */
{
  if ((R[n]&0x00000001)==0) T=0;
  else T=1;
  R[n]>>=1;
  if (T==1) R[n]|=0x80000000;
  else R[n]&=0x7FFFFFFF;
  PC+=2;
}

static void RTE(void) /* RTE */
{
  unsigned long temp;
  temp=PC;
  PC=Read_Long(R[15])+4;
  R[15]+=4;
  SR=Read_Long(R[15])&0x000003F3;
  R[15]+=4;
  Delay_Slot(temp+2);
}

static void RTS(void) /* RTS */
{
  unsigned long temp;
  temp=PC;
  PC=PR+4;
  Delay_Slot(temp+2);
}

static void SETT(void) /* SETT */
{
  T=1;
  PC+=2;
}

static void SHAL(long n) /* SHAL Rn (Same as SHLL) */
{
  if ((R[n]&0x80000000)==0) T=0;
  else T=1;
  R[n]<<=1;
  PC+=2;
}

static void SHAR(long n) /* SHAR Rn */
{
  long temp;
  if ((R[n]&0x00000001)==0) T=0;
  else T=1;
  if ((R[n]&0x80000000)==0) temp=0;
  else temp=1;
  R[n]>>=1;
  if (temp==1) R[n]|=0x80000000;
  else R[n]&=0x7FFFFFFF;
  PC+=2;
}

static void SHLL(long n) /* SHLL Rn (Same as SHAL) */
{
  if ((R[n]&0x80000000)==0) T=0;
  else T=1;
  R[n]<<=1;
  PC+=2;
}

static void SHLL2(long n) /* SHLL2 Rn */
{
  R[n]<<=2;
  PC+=2;
}

static void SHLL8(long n) /* SHLL8 Rn */
{
  R[n]<<=8;
  PC+=2;
}

static void SHLL16(long n) /* SHLL16 Rn */
{
  R[n]<<=16;
  PC+=2;
}

static void SHLR(long n) /* SHLR Rn */
{
  if ((R[n]&0x00000001)==0) T=0;
  else T=1;
  R[n]>>=1;
  R[n]&=0x7FFFFFFF;
  PC+=2;
}

static void SHLR2(long n) /* SHLR2 Rn */
{
  R[n]>>=2;
  R[n]&=0x3FFFFFFF;
  PC+=2;
}

static void SHLR8(long n) /* SHLR8 Rn */
{
  R[n]>>=8;
  R[n]&=0x00FFFFFF;
  PC+=2;
}

static void SHLR16(long n) /* SHLR16 Rn */
{
  R[n]>>=16;
  R[n]&=0x0000FFFF;
  PC+=2;
}

static void SLEEP(void) /* SLEEP */
{
  PC-=2;
  Wait_for_exception;
}

static void STCSR(long n) /* STC SR,Rn */
{
  R[n]=SR;
  PC+=2;
}

static void STCGBR(long n) /* STC GBR,Rn */
{
  R[n]=GBR;
  PC+=2;
}

static void STCVBR(long n) /* STC VBR,Rn */
{
  R[n]=VBR;
  PC+=2;
}

static void STCMSR(long n) /* STC.L SR,@-Rn */
{
  R[n]-=4;
  Write_Long(R[n],SR);
  PC+=2;
}

static void STCMGBR(long n) /* STC.L GBR,@-Rn */
{
  R[n]-=4;
  Write_Long(R[n],GBR);
  PC+=2;
}

static void STCMVBR(long n) /* STC.L VBR,@-Rn */
{
  R[n]-=4;
  Write_Long(R[n],VBR);
  PC+=2;
}

static void STSMACH(long n) /* STS MACH,Rn */
{
  R[n]=MACH;
  PC+=2;
}

static void STSMACL(long n) /* STS MACL,Rn */
{
  R[n]=MACL;
  PC+=2;
}

static void STSPR(long n) /* STS PR,Rn */
{
  R[n]=PR;
  PC+=2;
}

static void STSMMACH(long n) /* STS.L MACH,@-Rn */
{
  R[n]-=4;
  Write_Long(R[n], MACH);
  PC+=2;
}

static void STSMMACL(long n) /* STS.L MACL,@-Rn */
{
  R[n]-=4;
  Write_Long(R[n],MACL);
  PC+=2;
}

static void STSMPR(long n) /* STS.L PR,@-Rn */
{
  R[n]-=4;
  Write_Long(R[n],PR);
  PC+=2;
}

static void SUB(long m,long n) /* SUB Rm,Rn */
{
  R[n]-=R[m];
  PC+=2;
}

static void SUBC(long m,long n) /* SUBC Rm,Rn */
{
  unsigned long tmp0,tmp1;
  tmp1=R[n]-R[m];
  tmp0=R[n];
  R[n]=tmp1-T;
  if (tmp0<tmp1) T=1;
  else T=0;
  if (tmp1<R[n]) T=1;
  PC+=2;
}

static void SUBV(long m,long n) /* SUBV Rm,Rn */
{
  long dest,src,ans;
  if ((long)R[n]>=0) dest=0;
  else dest=1;
  if ((long)R[m]>=0) src=0;
  else src=1;
  src+=dest;
  R[n]-=R[m];
  if ((long)R[n]>=0) ans=0;
  else ans=1;
  ans+=dest;
  if (src==1) {
    if (ans==1) T=1;
    else T=0;
  }
  else T=0;
  PC+=2;
}

static void SWAPB(long m,long n) /* SWAP.B Rm,Rn */
{
  unsigned long temp0,temp1;
  temp0=R[m]&0xffff0000;
  temp1=(R[m]&0x000000ff)<<8;
  R[n]=(R[m]>>8)&0x000000ff;
  R[n]=R[n]|temp1|temp0;
  PC+=2;
}

static void SWAPW(long m,long n) /* SWAP.W Rm,Rn */
{
  unsigned long temp;
  temp=(R[m]>>16)&0x0000FFFF;
  R[n]=R[m]<<16;
  R[n]|=temp;
  PC+=2;
}

static void TAS(long n) /* TAS.B @Rn */
{
  long temp;
  temp=(long)Read_Byte(R[n]); /* Bus Lock enable */
  if (temp==0) T=1;
  else T=0;
  temp|=0x00000080;
  Write_Byte(R[n],temp); /* Bus Lock disable */
  PC+=2;
}

static void TRAPA(long i) /* TRAPA #imm */
{
  long imm;
  imm=(0x000000FF & i);
  R[15]-=4;
  Write_Long(R[15],SR);
  R[15]-=4;
  Write_Long(R[15],PC-2);
  PC=Read_Long(VBR+(imm<<2))+4;
}

static void TST(long m,long n) /* TST Rm,Rn */
{
  if ((R[n]&R[m])==0) T=1;
  else T=0;
  PC+=2;
}

static void TSTI(long i) /* TEST #imm,R0 */
{
  long temp;
  temp=R[0]&(0x000000FF & (long)i);
  if (temp==0) T=1;
  else T=0;
  PC+=2;
}

static void TSTM(long i) /* TST.B #imm,@(R0,GBR) */
{
  long temp;
  temp=(long)Read_Byte(GBR+R[0]);
  temp&=(0x000000FF & (long)i);
  if (temp==0) T=1;
  else T=0;
  PC+=2;
}

static void XOR(long m,long n) /* XOR Rm,Rn */
{
  R[n]^=R[m];
  PC+=2;
}

static void XORI(long i) /* XOR #imm,R0 */
{
  R[0]^=(0x000000FF & (long)i);
  PC+=2;
}

static void XORM(long i) /* XOR.B #imm,@(R0,GBR) */
{
  long temp;
  temp=(long)Read_Byte(GBR+R[0]);
  temp^=(0x000000FF & (long)i);
  Write_Byte(GBR+R[0],temp);
  PC+=2;
}

static void XTRCT(long m,long n) /* XTRCT Rm,Rn */
{
  unsigned long temp;
  temp=(R[m]<<16)&0xFFFF0000;
  R[n]=(R[n]>>16)&0x0000FFFF;
  R[n]|=temp;
  PC+=2;
}
