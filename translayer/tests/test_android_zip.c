#include "android_zip.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <zlib.h>
static void p16(unsigned char *p, unsigned v) { p[0]=(unsigned char)v; p[1]=(unsigned char)(v>>8); }
static void p32(unsigned char *p, unsigned v) { p[0]=(unsigned char)v; p[1]=(unsigned char)(v>>8); p[2]=(unsigned char)(v>>16); p[3]=(unsigned char)(v>>24); }
static size_t make_archive(unsigned char *b, const char *name, const unsigned char *data,
    size_t len, unsigned method, int bad_crc, int descriptor) {
    unsigned char compressed[4096]; size_t cs=len, n=strlen(name), pos=0, cd;
    uLong crc=crc32(0L,Z_NULL,0); crc=crc32(crc,data,(uInt)len);
    if (method==8) { z_stream z; memset(&z,0,sizeof(z)); assert(deflateInit2(&z,Z_BEST_COMPRESSION,Z_DEFLATED,-MAX_WBITS,8,Z_DEFAULT_STRATEGY)==Z_OK); z.next_in=(Bytef *)data; z.avail_in=(uInt)len; z.next_out=compressed; z.avail_out=sizeof(compressed); assert(deflate(&z,Z_FINISH)==Z_STREAM_END); cs=z.total_out; assert(deflateEnd(&z)==Z_OK); }
    else memcpy(compressed,data,len);
    memset(b,0,30); p32(b,0x04034b50); p16(b+4,20); p16(b+6,descriptor?8u:0u); p16(b+8,method); p32(b+14,descriptor?0u:(bad_crc?(unsigned)crc^1u:(unsigned)crc)); p32(b+18,descriptor?0u:(unsigned)cs); p32(b+22,descriptor?0u:(unsigned)len); p16(b+26,(unsigned)n); pos=30; memcpy(b+pos,name,n); pos+=n; memcpy(b+pos,compressed,cs); pos+=cs;
    if (descriptor) { p32(b+pos,0x08074b50); p32(b+pos+4,bad_crc?(unsigned)crc^1u:(unsigned)crc); p32(b+pos+8,(unsigned)cs); p32(b+pos+12,(unsigned)len); pos+=16; }
    cd=pos; memset(b+pos,0,46); p32(b+pos,0x02014b50); p16(b+pos+4,20); p16(b+pos+6,20); p16(b+pos+8,descriptor?8u:0u); p16(b+pos+10,method); p32(b+pos+16,bad_crc?(unsigned)crc^1u:(unsigned)crc); p32(b+pos+20,(unsigned)cs); p32(b+pos+24,(unsigned)len); p16(b+pos+28,(unsigned)n); pos+=46; memcpy(b+pos,name,n); pos+=n;
    memset(b+pos,0,22); p32(b+pos,0x06054b50); p16(b+pos+8,1); p16(b+pos+10,1); p32(b+pos+12,(unsigned)(pos-cd)); p32(b+pos+16,(unsigned)cd); return pos+22;
}
static void test_method(unsigned method, int descriptor) {
    static const unsigned char expected[]="Streaming Android APK asset test data";
    unsigned char got[64]; size_t total=0; ApexZipArchive *a=NULL; ApexZipReader *r=NULL;
    unsigned char bytes[8192];
    size_t length=make_archive(bytes,"assets/test.bin",expected,sizeof(expected)-1,method,0,descriptor);
    FILE *file=fopen("build/android_zip_test.apk","wb"); assert(file);
    assert(fwrite(bytes,1,length,file)==length); assert(fclose(file)==0);
    assert(apex_zip_archive_open("build/android_zip_test.apk",&a)==APEX_ZIP_OK);
    assert(apex_zip_entry_open(a,"assets/test.bin",&r,NULL)==APEX_ZIP_OK);
    assert(apex_zip_reader_seek(&r, 5u) == APEX_ZIP_OK);
    { unsigned char part[8]; size_t part_n=0; assert(apex_zip_reader_read(r,part,4u,&part_n)==APEX_ZIP_OK); assert(part_n==4u); assert(memcmp(part,expected+5u,4u)==0); }
    assert(apex_zip_reader_seek(&r, 0u) == APEX_ZIP_OK);
    assert(apex_zip_reader_seek(&r, UINT64_MAX) == APEX_ZIP_ERR_RANGE);
    { ApexZipReader *bad=NULL; assert(apex_zip_entry_open(a,"../escape",&bad,NULL)==APEX_ZIP_ERR_PATH); assert(apex_zip_entry_open(a,"assets\\escape",&bad,NULL)==APEX_ZIP_ERR_PATH); }
    while(total<sizeof(expected)-1) { size_t n=0; assert(apex_zip_reader_read(r,got+total,7,&n)==APEX_ZIP_OK); assert(n>0 && n<=7); total+=n; }
    { size_t n=1; assert(apex_zip_reader_read(r,got,sizeof(got),&n)==APEX_ZIP_OK); assert(n==0); }
    assert(memcmp(got,expected,sizeof(expected)-1)==0);
    assert(apex_zip_reader_close(r)==APEX_ZIP_OK); apex_zip_archive_close(a); remove("build/android_zip_test.apk");
}
int main(void) {
    ApexZipArchive *a=NULL; ApexZipReader *r=NULL; unsigned char out[64]; size_t n=0;
    test_method(0,0); test_method(8,0); test_method(0,1); test_method(8,1);
    {
        static const unsigned char payload[]="Streaming Android APK asset test data";
        unsigned char bytes[8192];
        size_t length=make_archive(bytes,"assets/test.bin",payload,sizeof(payload)-1,0,1,0);
        FILE *file=fopen("build/android_zip_bad_crc.apk","wb"); assert(file);
        assert(fwrite(bytes,1,length,file)==length); assert(fclose(file)==0);
    }
    assert(apex_zip_archive_open("build/android_zip_bad_crc.apk",&a)==APEX_ZIP_OK);
    assert(apex_zip_entry_open(a,"assets/test.bin",&r,NULL)==APEX_ZIP_OK);
    assert(apex_zip_reader_read(r,out,sizeof(out),&n)==APEX_ZIP_ERR_CHECKSUM);
    assert(n==sizeof("Streaming Android APK asset test data")-1);
    apex_zip_reader_close(r); apex_zip_archive_close(a); remove("build/android_zip_bad_crc.apk");
    puts("Android ZIP streaming reader: PASS"); return 0;
}
