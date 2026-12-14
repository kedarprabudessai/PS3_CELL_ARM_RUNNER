package org.cellarmlab.player;

import java.io.*;
import java.security.*;
import java.util.Locale;
import java.util.zip.*;

// Read only a single bounded executable. Never unpack paths supplied by an archive.
final class GuestFile {
    static final int MAX = 32*1024*1024;
    static final String PONG="65a4d0168fafacbb4d6bde6a51313836925e4134ba3571807dc77bcd632116a6";
    static final String FLIGHT="2dd4b7b5eb94da0bba607fb675c21a0cf6e3ad8dd25ff8a036c1ca84b3f06768";
    static String keyName(String key,String fallback) {
        return key.equals(PONG)?"Ping Pong":key.equals(FLIGHT)?"Basicwater":fallback;
    }
    static void require(boolean value,String reason) throws IOException {
        if(!value)throw new IOException(reason);
    }
    static byte[] read(InputStream in,int n) throws IOException {
        byte[] b=new byte[n];
        new DataInputStream(in).readFully(b);
        return b;
    }
    static long le32(byte[] b,int p){
        return ((b[p]&255L)|((b[p+1]&255L)<<8)|((b[p+2]&255L)<<16)|((b[p+3]&255L)<<24));
    }
    // ZIP entries are forward-only. Bound skipped data to keep giant images manageable.
    private static void position(InputStream in,long current,long target)throws IOException{
        if(in instanceof FileInputStream){
            ((FileInputStream)in).getChannel().position(target);
            return;
        }
        require(target>=current&&target<=256L*1024*1024,
                "The ZIP requires random access or a long scan. Extract and select its ISO directly.");
        while(current<target){
            long step=in.skip(target-current);
            require(step>0,"Truncated ZIP disc image.");
            current+=step;
        }
    }
    static InputStream iso(InputStream in) throws IOException {
        position(in,0,32768);
        long pos=32768+2048;
        byte[] volume=read(in,2048);
        require(volume[0]==1&&new String(volume,1,5,"US-ASCII").equals("CD001")
            &&volume[128]==0&&volume[129]==8,"Expected a readable ISO 9660 disc with 2048-byte sectors.");
        long sector=le32(volume,158),len=le32(volume,166);
        for(String component:new String[]{"PS3_GAME","USRDIR","EBOOT.BIN"}){
            require(len>0&&len<=4*1024*1024,"Unsupported disc directory size.");
            position(in,pos,sector*2048);
            pos=sector*2048+len;
            byte[] dir=read(in,(int)len);
            boolean found=false;
            for(int p=0;p<dir.length;){
                int size=dir[p]&255;
                if(size==0){p=(p/2048+1)*2048;continue;}
                require(size>=34&&p+size<=dir.length&&33+(dir[p+32]&255)<=size,"Malformed disc directory.");
                String name=new String(dir,p+33,dir[p+32]&255,"US-ASCII").split(";",2)[0];
                if(component.equalsIgnoreCase(name)){
                    require((dir[p+25]&128)==0,"Multi-extent entries are unsupported.");
                    sector=le32(dir,p+2);len=le32(dir,p+10);found=true;break;
                }
                p+=size;
            }
            require(found,"Missing "+component+" in PS3 disc image.");
        }
        require(len>=64&&len<MAX,"Disc executable must be smaller than 32 MiB.");
        position(in,pos,sector*2048);
        final long length=len;
        return new FilterInputStream(in){
            long left=length;
            public int read(byte[] b,int off,int n)throws IOException{
                if(left==0)return -1;
                int k=super.read(b,off,(int)Math.min(n,left));
                require(k>0,"Truncated disc executable.");left-=k;return k;
            }
        };
    }
    static InputStream select(FileInputStream raw,String name) throws IOException {
        if(name.toLowerCase(Locale.ROOT).endsWith(".iso"))return iso(raw);
        BufferedInputStream in=new BufferedInputStream(raw);
        in.mark(8);
        int kind=new DataInputStream(in).readInt();in.reset();
        if(kind==0x7f504b47)throw new IOException("PKG installers are unsupported. Select a developer SELF or PowerPC64 ELF.");
        if(kind==0x53434555)throw new IOException("Firmware is not a game. Select an executable.");
        if(kind!=0x504b0304){
            require(kind==0x53434500||kind==0x7f454c46,"Unknown file. Choose a readable SELF, ELF, EBOOT.BIN, ISO or ZIP.");
            return in;
        }
        ZipInputStream zip=new ZipInputStream(in);
        byte[] discard=new byte[16384];int scanned=0;
        for(int i=0;i<2048;i++){
            ZipEntry e=zip.getNextEntry();if(e==null)break;
            String path=e.getName().toLowerCase(Locale.ROOT);
            if(path.endsWith(".iso"))return iso(zip);
            if(!e.isDirectory()&&(path.endsWith(".self")||path.endsWith(".elf")||path.equals("eboot.bin")||path.endsWith("/eboot.bin")))return zip;
            int n;
            while((n=zip.read(discard))!=-1){
                scanned+=n;
                require(scanned<MAX,"Too much data before the executable. Select it directly.");
            }
        }
        throw new IOException("No supported executable in this ZIP.");
    }
    // Check the embedded ELF and program table before pairing external code.
    // Layout equality cannot authenticate the contents. Use trusted inputs only.
    static String pair(FileInputStream isoFile,FileInputStream program,File tmp)throws Exception{
        String key=copy(program,"program.elf",tmp);
        try(InputStream in=iso(isoFile);RandomAccessFile elf=new RandomAccessFile(tmp,"r")){
            java.nio.ByteBuffer h=java.nio.ByteBuffer.wrap(read(in,112));
            require(h.getInt(0)==0x53434500,"Expected a SELF in the selected disc.");
            long eh=h.getLong(48),ph=h.getLong(56);
            require(eh>=112&&eh<=1048576&&ph>=eh+64&&ph<=1048576,"Unsupported SELF layout.");
            read(in,(int)eh-112);
            byte[] header=read(in,64),other=new byte[64];
            elf.readFully(other);
            require(java.util.Arrays.equals(header,other),"ELF header does not match this disc.");
            int count=java.nio.ByteBuffer.wrap(header).getShort(56);
            require(count>0&&count<=128,"Invalid segment count.");
            read(in,(int)(ph-eh-64));
            other=new byte[count*56];elf.readFully(other);
            require(java.util.Arrays.equals(read(in,other.length),other),"ELF segments do not match this disc.");
        }
        return key;
    }
    static String copy(FileInputStream raw,String name,File tmp) throws Exception {
        MessageDigest digest=MessageDigest.getInstance("SHA-256");
        int length=0;
        try(InputStream in=select(raw,name);OutputStream out=new FileOutputStream(tmp)){
            byte[] data=new byte[65536];
            int n;
            while((n=in.read(data))!=-1){
                length+=n;require(length<MAX,"Executables must be smaller than 32 MiB.");
                digest.update(data,0,n);out.write(data,0,n);
            }
        }
        require(length>=64,"Truncated executable.");
        try(RandomAccessFile disk=new RandomAccessFile(tmp,"r")){
            int magic=disk.readInt();
            if(magic==0x53434500){
                require(length>=112,"Truncated SELF header.");
                disk.seek(48);long offset=disk.readLong(),ph=disk.readLong();
                disk.seek(72);long meta=disk.readLong();
                require(offset>=64&&offset<=length-64,"Invalid SELF header.");disk.seek(offset+56);
                int count=disk.readUnsignedShort();
                require(count>0&&count<=128&&ph>=0&&ph<=length-count*56&&meta>=0&&meta<=length-count*32,
                        "Invalid SELF segment table.");
                for(int i=0;i<count;i++){
                    disk.seek(ph+56L*i);
                    if(disk.readInt()!=1)continue;
                    disk.seek(meta+32L*i+8);long stored=disk.readLong();
                    disk.seek(meta+32L*i+24);
                    if(stored!=0&&disk.readLong()==1)
                        throw new IOException("Protected PS3 executable. Select this ISO and its matching trusted PowerPC ELF together.");
                }
                disk.seek(offset);magic=disk.readInt();
            }
            require(magic==0x7f454c46&&disk.readUnsignedShort()==0x0202,"Expected a big-endian 64-bit ELF inside the file.");
            disk.skipBytes(12);require(disk.readUnsignedShort()==21,"The executable is not PowerPC64.");
        }
        StringBuilder key=new StringBuilder();
        for(byte b:digest.digest())key.append(String.format(Locale.ROOT,"%02x",b&255));
        return key.toString();
    }
}
