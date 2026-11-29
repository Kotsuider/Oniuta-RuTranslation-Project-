#define DllMain UnusedDllMain
#include "version.c"
#include "test_cache_relocations.h"
__attribute__((naked)) static int ParseName(void* fn, const char* input, char* output, const char** end) {
 __asm__ __volatile__("push %ebp\nmov %esp,%ebp\npush %ebx\npush %esi\npush %edi\nmov 8(%ebp),%ebx\nmov 12(%ebp),%edx\nmov 16(%ebp),%ecx\nxor %eax,%eax\npush $0\npush $0\npush 20(%ebp)\ncall *%ebx\nadd $12,%esp\npop %edi\npop %esi\npop %ebx\nleave\nret\n");
}
__attribute__((naked)) static void CacheStore(void*fn,UINT code,int width,int height,const void*data,int origin,int advance) {
 __asm__ __volatile__("push %ebp\nmov %esp,%ebp\npush %ebx\nmov 8(%ebp),%ebx\nmov 12(%ebp),%eax\nmov 16(%ebp),%ecx\npush 32(%ebp)\npush 28(%ebp)\npush 20(%ebp)\npush 24(%ebp)\ncall *%ebx\nadd $16,%esp\npop %ebx\nleave\nret\n");
}
__attribute__((naked)) static void* CacheLookup(void*fn,UINT code,int*w,int*h,int*o,int*a) {
 __asm__ __volatile__("push %ebp\nmov %esp,%ebp\npush %ebx\nmov 8(%ebp),%ebx\nmov 12(%ebp),%eax\npush 28(%ebp)\npush 24(%ebp)\npush 20(%ebp)\npush 16(%ebp)\ncall *%ebx\nadd $16,%esp\npop %ebx\nleave\nret\n");
}
/* Enter the real engine advance tail with its original stack layout. */
__attribute__((naked)) static void TestAdvance(void* site,void* position,void* window,UINT code,int half) {
 __asm__ __volatile__(
 "push %ebp\n mov %esp,%ebp\n push %ebx\n push %esi\n push %edi\n"
 "mov 8(%ebp),%ebx\n mov 12(%ebp),%esi\n mov 16(%ebp),%edi\n"
 "push 24(%ebp)\n push 20(%ebp)\n push $0\n call 1f\n add $12,%esp\n"
 "pop %edi\n pop %esi\n pop %ebx\n leave\n ret\n"
 "1: sub $12,%esp\n push %esi\n push %edi\n push %ebx\n push %ebp\n jmp *%ebx\n");
}
__attribute__((naked)) static void TestWideAdvance(void* site,void* position,void* window,UINT code) {
 __asm__ __volatile__(
 "push %ebp\n mov %esp,%ebp\n push %ebx\n push %esi\n push %edi\n"
 "mov 8(%ebp),%ebx\n mov 12(%ebp),%esi\n mov 16(%ebp),%edi\n"
 "push 20(%ebp)\n push $0\n call 1f\n add $8,%esp\n"
 "pop %edi\n pop %esi\n pop %ebx\n leave\n ret\n"
 "1: sub $8,%esp\n push %esi\n push %edi\n push %ebx\n push %ebp\n jmp *%ebx\n");
}
/* Enter the fit-check call site, then run the original page/line decision. */
__attribute__((naked)) static int TestFontFit(void* site,void* position,void* window,UINT code) {
 __asm__ __volatile__(
 "push %ebp\n mov %esp,%ebp\n push %ebx\n push %esi\n push %edi\n"
 "mov 8(%ebp),%ebx\n mov 12(%ebp),%edi\n mov 16(%ebp),%esi\n"
 "push $0\n push 20(%ebp)\n push $2\n call 1f\n add $12,%esp\n"
 "pop %edi\n pop %esi\n pop %ebx\n leave\n ret\n"
 "1: push %esi\n push %edi\n push %ebx\n mov %ebx,%eax\n mov 20(%esi),%ebx\n jmp *%eax\n");
}
static LONG WINAPI Crash(PEXCEPTION_POINTERS e){printf("Exception EIP=%08lX addr=%08lX eax=%08lX esi=%08lX\n",e->ContextRecord->Eip,(DWORD)e->ExceptionRecord->ExceptionInformation[1],e->ContextRecord->Eax,e->ContextRecord->Esi);return EXCEPTION_CONTINUE_SEARCH;}
int main(int argc, char** argv) {
 setbuf(stdout,NULL);puts("Start test");
 FILE*fp=fopen(argc>1?argv[1]:"../oni_sc.exe","rb");if(!fp)return 10;
 fseek(fp,0,SEEK_END);long fileSize=ftell(fp);rewind(fp);BYTE*file=malloc(fileSize);fread(file,1,fileSize,fp);fclose(fp);
 IMAGE_DOS_HEADER*dos=(IMAGE_DOS_HEADER*)file;IMAGE_NT_HEADERS*nt=(IMAGE_NT_HEADERS*)(file+dos->e_lfanew);
 HMODULE image=(HMODULE)VirtualAlloc(NULL,nt->OptionalHeader.SizeOfImage,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
 if(image) {memcpy(image,file,nt->OptionalHeader.SizeOfHeaders);IMAGE_SECTION_HEADER*sec=IMAGE_FIRST_SECTION(nt);int j;for(j=0;j<nt->FileHeader.NumberOfSections;++j)memcpy((BYTE*)image+sec[j].VirtualAddress,file+sec[j].PointerToRawData,sec[j].SizeOfRawData);}
 free(file);
 if(image){DWORD delta=(DWORD)image-0x400000;size_t r;for(r=0;r<sizeof(testRelocs)/sizeof(testRelocs[0]);++r) *(DWORD*)((BYTE*)image+testRelocs[r])+=delta;}

 if(!image){printf("Map failed: %lu\n",GetLastError());return 1;}
 printf("Mapped at %p\n",image);
 if(!InstallNativeCyrillic(image))return 2;
 puts("Patched");

 { char tempDir[MAX_PATH],tempFile[MAX_PATH];
   GetTempPathA(MAX_PATH,tempDir);GetTempFileNameA(tempDir,"oni",0,tempFile);
   WritePrivateProfileStringA("GlyphAdvance","U043C","2",tempFile);
   WritePrivateProfileStringA("GlyphAdvance","U002D","-3",tempFile);
   LoadGlyphAdvance(tempFile);DeleteFileA(tempFile);
   if(g_GlyphAdvance[0xEC]!=2 || g_GlyphAdvance[0x2D]!=-3 || g_GlyphAdvance[0xE0]!=0)return 41;
   memset(g_GlyphAdvance,0,sizeof g_GlyphAdvance);
   puts("PASS: Unicode config keys map to CP1251 bytes, including negative spacing.");
 }
 { BYTE position[64]={0}, window[0x3434]={0};
   UINT codes[]={0xEC,0xF9,0xF8,0xFB,0xCF,0xF4,0x2D,0xE0,0x8175};
   int j;*(int*)(window+0x3430)=28;
   for(j=0;j<7;++j)g_GlyphAdvance[codes[j]]=j==6?-3:2;
   for(j=0;j<9;++j) {
     int half;for(half=0;half<=1;++half) {
       *(int*)(position+0x30)=100;
       TestAdvance((BYTE*)image+0x14EC10,position,window,codes[j],half);
       int expected=100+(half?14:28)+(half&&j<7?(j==6?-3:2):0);
       if(*(int*)(position+0x30)!=expected){printf("Advance failure code=%X half=%d got=%d expected=%d\n",codes[j],half,*(int*)(position+0x30),expected);return 40;}
     }
   }
   memset(g_GlyphAdvance,0,sizeof g_GlyphAdvance);
   puts("PASS: actual engine advance tail applies individual spacing; default and DBCS steps preserved.");
 }

 /* Use two real proportional fonts, multiple sizes and all renderer sampling modes. */
 { const WCHAR* faces[]={L"Arial",L"Times New Roman"};
   BYTE position[64]={0},window[0x3438]={0};
   HDC dc=CreateCompatibleDC(NULL);int f,size,mode;
   const unsigned char sample[]={0xCC,0xE8,0xF3,0xF0,0xE0,0x20,0xEC,0xF9,0xF8,0xFB,0xCF,0xF4,0x2D,0xED,0xE8,0xE1,0xEE,0xF1,0xE8,0x2E,0};
   g_FontMetrics=1;g_GlyphAdvance[0xEC]=16;g_GlyphAdvance[0x2D]=-16;
   for(f=0;f<2;++f)for(size=23;size<=28;size+=5)for(mode=0;mode<3;++mode) {
     HFONT font=CreateFontW(size*(1<<mode),0,0,0,FW_NORMAL,0,0,0,RUSSIAN_CHARSET,0,0,0,0,faces[f]);
     HGDIOBJ old=SelectObject(dc,font);
     *(HFONT*)((BYTE*)image+0x106165C)=font;
     *(int*)((BYTE*)image+0x19A3370)=size;
     *(int*)((BYTE*)image+0xD3D218)=mode;
     *(int*)position=size;*(int*)(window+0x3430)=size-1;
     int j,total=0;*(int*)(position+0x30)=0;
     for(j=0;sample[j];++j) {
       char raw=sample[j];WCHAR unicode;SIZE extent;
       MultiByteToWideChar(1251,0,&raw,1,&unicode,1);GetTextExtentPoint32W(dc,&unicode,1,&extent);
       int width=(extent.cx+(1<<mode)/2)/(1<<mode);
       total+=width;
       TestAdvance((BYTE*)image+0x14EC10,position,window,sample[j],j%2);
       if(*(int*)(position+0x30)!=total){printf("Font advance failed font=%d size=%d mode=%d code=%X got=%d expected=%d\n",f,size,mode,sample[j],*(int*)(position+0x30),total);return 42;}
       *(int*)(position+0x30)-=width;
       TestWideAdvance((BYTE*)image+0x14EDDB,position,window,sample[j]);
       if(*(int*)(position+0x30)!=total)return 45;
       *(int*)(window+0x10)=total+width;*(int*)(window+0x14)=100;
       *(int*)(position+0x34)=10000;
       if(TestFontFit((BYTE*)image+0x14F001,position,window,sample[j])!=2)return 43;
       *(int*)(window+0x10)=total+width-1;
       if(TestFontFit((BYTE*)image+0x14F001,position,window,sample[j])!=1)return 44;
     }
     SelectObject(dc,old);DeleteObject(font);
   }
   DeleteDC(dc);g_FontMetrics=0;memset(g_GlyphAdvance,0,sizeof g_GlyphAdvance);
   *(HFONT*)((BYTE*)image+0x106165C)=NULL;
   puts("PASS: real engine advances and wrap checks match GDI font widths (2 fonts, 2 sizes, 3 sampling modes); manual corrections ignored.");
 }

 BYTE* shim=VirtualAlloc(NULL,4096,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
 BYTE* site=(BYTE*)image+0xC4FA7;
 static const BYTE stock[]={0x8B,0x0B,0x83,0xF9,0xFF};
 static const BYTE wrapper[]={0x60,0xE8,0,0,0,0,0x61,0x8B,0x0B,0x83,0xF9,0xFF,0xC3};
 memcpy(shim,wrapper,sizeof wrapper);site[0]=0xE8;*(LONG*)(site+1)=(LONG)(shim-(site+5));
 shim[0]=0x90;
 if(RestoreChineseTextRewrite((BYTE*)image,shim,4096)){puts("Unexpected hook accepted");return 20;}
 shim[0]=0x60;
 if(!RestoreChineseTextRewrite((BYTE*)image,shim,4096)||memcmp(site,stock,sizeof stock)){puts("Chinese rewrite hook not removed");return 21;}
 if(!RestoreChineseTextRewrite((BYTE*)image,shim,4096)){puts("Rewrite restore not idempotent");return 22;}
 VirtualFree(shim,0,MEM_RELEASE);
 puts("PASS: Chinese in-place rewrite removed only for the verified hook signature.");
 DWORD oldProt; VirtualProtect((BYTE*)image+0x1E5000,0x1000,PAGE_READWRITE,&oldProt);
 /* Call original engine cache store/lookup through the installed hooks. */
 *(DWORD*)((BYTE*)image+0x19A3370)=28;
 *(DWORD*)((BYTE*)image+0xD3D218)=0;
 *(DWORD*)((BYTE*)image+0x1044950)=0;
 *(void**)((BYTE*)image+0x1E525C)=(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"),"GlobalAlloc");
 *(void**)((BYTE*)image+0x1E5280)=(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"),"GlobalLock");
 BYTE bitmapA[4]={17,17,17,17},bitmapB[4]={34,34,34,34};
 BYTE* copyCall=(BYTE*)image+0xA2A19;
 *(LONG*)(copyCall+1)=(LONG)((BYTE*)memcpy-(copyCall+5));
 puts("Calling cache store");
 CacheStore((BYTE*)image+0xA2940,0xE0,2,2,bitmapA,0,15);
 CacheStore((BYTE*)image+0xA2940,0xE1,2,2,bitmapB,0,15);
 int w,h,o,a;
 void*pa=CacheLookup((BYTE*)image+0xA2A30,0xE0,&w,&h,&o,&a);
 if(!pa||w!=2||h!=2||memcmp(pa,bitmapA,4)) {puts("Cache A failed");return 5;}
 void*pb=CacheLookup((BYTE*)image+0xA2A30,0xE1,&w,&h,&o,&a);
 if(!pb||pa==pb||memcmp(pb,bitmapB,4)||memcmp(pa,bitmapA,4)){puts("Cache independence failed");return 6;}
 puts("PASS: real engine cache stores independent Cyrillic glyphs; earlier bitmap survives later glyphs.");
 ClearCyrGlyphCache();
 const char*inputs[]={"\x81\x79\"\xD5\xE8\xEC\xFD\xEA\xE0\"\x81\x7A\"dialogue\"","\x81\x79\"\xCA\xEE\xF5\xE0\xF0\xF3\"\x81\x7A\"dialogue\"","\x81\x79\"\xA8\xE6\xE8\xEA \xE8 \xB8\xEB\xEA\xE0\"\x81\x7A\"dialogue\""};
 int i;for(i=0;i<3;++i){char output[1024]={0};const char*end=0;int n=ParseName((BYTE*)image+0xC8A80,inputs[i],output,&end);const char*close=strchr(inputs[i]+3,'"');int expected=(int)(close-(inputs[i]+3));if(n!=expected||memcmp(output,inputs[i]+3,n)||end!=close+3){printf("Parse failure %d: n=%d expected=%d end=%ld\n",i,n,expected,(long)(end-inputs[i]));return 3;}}
 g_NativeCyrillic=1;
 { size_t t;int found=0;wchar_t decoded[256];
   for(t=0;t<sizeof(g_LegacyTitles)/sizeof(g_LegacyTitles[0]);++t) {
     if(!strcmp(g_LegacyTitles[t].oldTitle,"Efn& pfqc|j (Cr)")) {
       DecodeRU_F_String(g_LegacyTitles[t].nativeTitle,decoded,256);
       if(wcscmp(decoded,L"День первый (воскресенье)")){puts("Legacy title decode failed");return 30;}
       found=1;
     }
   }
   if(!found)return 31;
   puts("PASS: legacy save caption converts exactly to native Cyrillic.");
 }

 HDC dc=CreateCompatibleDC(NULL);
 HFONT font=CreateFontW(28,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,RUSSIAN_CHARSET,0,0,0,0,L"Arial");
 HGDIOBJ old=SelectObject(dc,font); MAT2 mat={{0,1},{0,0},{0,0},{0,1}};
 for(i=0;i<256;++i) {
     if(i<0xC0 && i!=0xA8 && i!=0xB8) continue;
     char raw[2]={(char)i,0};wchar_t w[2]={0};
     MultiByteToWideChar(1251,0,raw,-1,w,2);
     GLYPHMETRICS ga={0},gw={0},gs={0};
     DWORD a=HookedGetGlyphOutlineA(dc,i,GGO_BITMAP,&ga,0,NULL,&mat);
     DWORD native=GetGlyphOutlineW(dc,w[0],GGO_BITMAP,&gw,0,NULL,&mat);
     DWORD signedByte=HookedGetGlyphOutlineA(dc,0xFFFFFF00u|(UINT)i,GGO_BITMAP,&gs,0,NULL,&mat);
     if(a==GDI_ERROR || a!=native || memcmp(&ga,&gw,sizeof ga) || signedByte!=native || memcmp(&gs,&gw,sizeof gs)) {
         printf("Glyph failure byte=%02X unicode=%04X a=%lu native=%lu signed=%lu\n",i,(UINT)w[0],a,native,signedByte);return 4;
     }
 }
 SelectObject(dc,old);DeleteObject(font);DeleteDC(dc);
 puts("PASS: all 66 Cyrillic glyphs match Unicode font metrics; signed bytes handled.");
 puts("PASS: actual oni_sc.exe name parser reads CP1251 and stops before dialogue (3 cases).");VirtualFree(image,0,MEM_RELEASE);return 0;
}
