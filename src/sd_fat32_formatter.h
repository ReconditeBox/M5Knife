#pragma once
// M5Knife FAT32-on-SD formatter. No filesystem APIs or hidden auto-formatting.
// Only writes the explicitly selected SD's 512-byte raw sectors.
// This module is freestanding and is host-unit-testable without ESP32 headers.
#include <stdint.h>
#include <string.h>

namespace M5Fat32 {
struct Layout {
  uint32_t start, partitionSectors, fatSectors, clusterCount, dataStart;
  uint8_t sectorsPerCluster;
};
typedef bool (*SectorWriter)(void* context, uint32_t lba, uint8_t* data);
typedef void (*Progress)(void* context, uint32_t written, uint32_t total);
static constexpr uint32_t MIN_CARD_SECTORS=1024UL*1024UL; // 512 MiB
static constexpr uint32_t MAX_CARD_SECTORS=268435456UL;  // 128 GiB
static constexpr uint32_t FIRST_SECTOR=2048;            // 1 MiB aligned
static constexpr uint32_t RESERVED=32;

static inline void put16(uint8_t* out, unsigned offset, uint16_t value) {
  out[offset]=(uint8_t)value;out[offset+1]=(uint8_t)(value>>8);
}
static inline void put32(uint8_t* out, unsigned offset, uint32_t value) {
  for(unsigned n=0;n<4;++n)out[offset+n]=(uint8_t)(value>>(n*8));
}
static inline uint32_t get32(const uint8_t* in, unsigned offset) {
  return (uint32_t)in[offset] | (uint32_t)in[offset+1]<<8 |
         (uint32_t)in[offset+2]<<16 | (uint32_t)in[offset+3]<<24;
}
static inline bool plan(uint32_t totalSectors,Layout& result) {
  if(totalSectors<MIN_CARD_SECTORS || totalSectors>MAX_CARD_SECTORS)return false;
  // Cluster sizes chosen to stay well inside FAT32's cluster-count limits.
  const uint8_t spc=totalSectors<=4194304UL?4:
                    totalSectors<=16777216UL?8:
                    totalSectors<=33554432UL?16:
                    totalSectors<=67108864UL?32:64;
  const uint32_t part=totalSectors-FIRST_SECTOR;
  uint32_t fat=1, clusters=0;
  bool stable=false;
  for(unsigned iteration=0;iteration<64;++iteration){
    if(part<=RESERVED+2ULL*fat)return false;
    clusters=(part-RESERVED-2*fat)/spc;
    const uint32_t needed=(uint32_t)(((uint64_t)clusters+2+127)/128);
    if(needed==fat){stable=true;break;}
    fat=needed;
  }
  if(!stable || clusters<65525 || clusters>0x0FFFFFF5UL)return false;
  if(FIRST_SECTOR+RESERVED+2ULL*fat+(uint64_t)clusters*spc > totalSectors)return false;
  result={FIRST_SECTOR,part,fat,clusters,
          (uint32_t)(FIRST_SECTOR+RESERVED+2*fat),spc};
  return true;
}
static inline void makeBoot(uint8_t sector[512],const Layout& l,uint32_t serial){
  memset(sector,0,512);
  sector[0]=0xEB;sector[1]=0x58;sector[2]=0x90;
  memcpy(sector+3,"MSDOS5.0",8);
  put16(sector,11,512);sector[13]=l.sectorsPerCluster;
  put16(sector,14,(uint16_t)RESERVED);sector[16]=2;
  sector[21]=0xF8;put16(sector,24,63);put16(sector,26,255);
  put32(sector,28,l.start);put32(sector,32,l.partitionSectors);
  put32(sector,36,l.fatSectors);
  put32(sector,44,2);put16(sector,48,1);put16(sector,50,6);
  sector[64]=0x80;sector[66]=0x29;put32(sector,67,serial);
  memcpy(sector+71,"M5KNIFE SD ",11);
  memcpy(sector+82,"FAT32   ",8);
  sector[510]=0x55;sector[511]=0xAA;
}
static inline void makeFsinfo(uint8_t sector[512],const Layout& l){
  memset(sector,0,512);
  put32(sector,0,0x41615252UL);
  put32(sector,484,0x61417272UL);
  put32(sector,488,l.clusterCount-1); // root directory occupies cluster 2
  put32(sector,492,3);
  put32(sector,508,0xAA550000UL);
}
static inline void makeMbr(uint8_t sector[512],const Layout& l){
  memset(sector,0,512);
  const unsigned off=446;
  sector[off+1]=0xFE;sector[off+2]=0xFF;sector[off+3]=0xFF;
  sector[off+4]=0x0C; // FAT32 with LBA addressing
  sector[off+5]=0xFE;sector[off+6]=0xFF;sector[off+7]=0xFF;
  put32(sector,off+8,l.start);
  put32(sector,off+12,l.partitionSectors);
  sector[510]=0x55;sector[511]=0xAA;
}
// Note: writes may take several seconds. Never call while USB MSC or HTTP SD
// operations are running, or while any SD File handle is open.
static inline bool format(const Layout& l,uint32_t serial,
                          SectorWriter write,Progress progress,void* context){
  if(!write)return false;
  uint8_t sector[512];
  // Clear FAT copies, including stale entries from any previous filesystem.
  // The first three entries reserve media marker, cluster 1 and root cluster.
  const uint32_t totalWrites=2*l.fatSectors+l.sectorsPerCluster+5;
  uint32_t done=0;
  for(unsigned copy=0;copy<2;++copy){
    const uint32_t start=l.start+RESERVED+copy*l.fatSectors;
    for(uint32_t i=0;i<l.fatSectors;++i){
      memset(sector,0,512);
      if(i==0){put32(sector,0,0x0FFFFFF8UL);put32(sector,4,0xFFFFFFFFUL);
               put32(sector,8,0x0FFFFFFFUL);}
      if(!write(context,start+i,sector))return false;
      if(progress && (++done%128==0))progress(context,done,totalWrites);
    }
  }
  memset(sector,0,512);
  for(uint32_t i=0;i<l.sectorsPerCluster;++i){
    if(!write(context,l.dataStart+i,sector))return false;
    ++done;
  }
  makeFsinfo(sector,l);
  if(!write(context,l.start+1,sector))return false;
  ++done;
  if(!write(context,l.start+7,sector))return false;
  ++done;
  makeBoot(sector,l,serial);
  if(!write(context,l.start+6,sector))return false;
  ++done;
  if(!write(context,l.start,sector))return false;
  ++done;
  // Commit the new partition table last. Until this write is complete,
  // the existing MBR is unchanged (although FAT/data sectors are modified).
  makeMbr(sector,l);
  if(!write(context,0,sector))return false;
  ++done;
  if(progress)progress(context,done,totalWrites);
  return true;
}
} // namespace M5Fat32
