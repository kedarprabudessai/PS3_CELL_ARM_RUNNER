package org.cellarmlab.player;
import java.io.*;
import java.nio.file.Files;

public class ImportCheck {
    public static void main(String[] args)throws Exception{
        File temp=File.createTempFile("celltest",".tmp");
        try{
            for(String name:args){
                try(FileInputStream in=new FileInputStream(name)){
                    String digest=GuestFile.copy(in,name,temp);
                    System.out.println("OK "+digest);
                }catch(IOException ex){
                    System.out.println("NO "+ex.getMessage());
                }
            }
        }finally{Files.deleteIfExists(temp.toPath());}
    }
}
