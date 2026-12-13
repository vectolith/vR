#include <cstdio>
#include <vector>
#include "psp_elf_imports.h"
int main(){
  std::vector<unsigned char> b(0x1000,0);
  auto p16=[&](size_t o,unsigned v){b[o]=v&0xFF;b[o+1]=v>>8;};
  auto p32=[&](size_t o,unsigned v){for(int i=0;i<4;i++)b[o+i]=(v>>(8*i))&0xFF;};
  b[0]=0x7F;b[1]='E';b[2]='L';b[3]='F';b[4]=1;b[5]=1;b[6]=1;
  p16(16,0xFFA0);p16(18,8);p32(20,1);p32(24,0x1000);p32(28,52);p32(32,84);p16(42,1);p16(44,3);p16(50,2);
  p32(52,1);p32(56,0);p32(60,0x1000);p32(68,0x1000);p32(72,0x1000);
  p32(84+40,1);p32(84+80,11);
  p32(84+40+16,0x800);p32(84+40+20,36);p32(84+80+16,0x900);p32(84+80+20,24);
  const char* s="\0.lib.stub\0.shstrtab\0";
  for(size_t i=0;s[i]||i<23;i++) b[0x900+i]=(unsigned char)s[i];
  p32(0x800,0x1300);p16(0x804,1);p16(0x806,0x101);p16(0x808,2);p16(0x80A,2);
  p32(0x80C,0x1400);p32(0x810,0x1400);p32(0x814,0x1400);p32(0x818,0xA1B2C3D4u);
  p32(0x81C,0x1410);p32(0x820,0x11223344u);
  const char* nm="sceTest"; for(int i=0;nm[i];i++) b[0x300+i]=(unsigned char)nm[i];
  std::vector<vr::psp::PspStubLibrary> libs;
  auto st=vr::psp::scan_import_stubs(b,libs);
  printf("status=%d libs=%zu\n",(int)st,libs.size());
  for(auto&l:libs) printf("lib=%s count=%u imports=%zu\n",l.name.c_str(),l.stub_count,l.imports.size());
}
