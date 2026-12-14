package org.cellarmlab.player;

import android.app.*;
import android.content.*;
import android.database.Cursor;
import android.graphics.*;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.*;
import android.provider.OpenableColumns;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.util.*;

public final class Library extends Activity {
    static final int BG=0xff0c111b, CARD=0xff192232, INK=0xffedf2fb, MUTED=0xffa8b7cd, MINT=0xff73eac2, BLUE=0xff93baff;
    private LinearLayout page;
    private boolean busy;
    private SharedPreferences names;
    private int dp(int n){return Math.round(n*getResources().getDisplayMetrics().density);}
    private GradientDrawable box(int color,int radius){
        GradientDrawable d=new GradientDrawable();d.setColor(color);d.setCornerRadius(dp(radius));return d;
    }
    private TextView text(String s,int size,int color,boolean bold){
        TextView t=new TextView(this);t.setText(s);t.setTextSize(size);t.setTextColor(color);
        if(bold)t.setTypeface(Typeface.DEFAULT_BOLD);
        t.setGravity(Gravity.CENTER_VERTICAL);t.setLineSpacing(0,1.1f);return t;
    }
    private LinearLayout row(){LinearLayout r=new LinearLayout(this);r.setGravity(Gravity.CENTER_VERTICAL);return r;}
    private void add(View v,int margin){
        LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(-1,-2);p.topMargin=dp(margin);
        page.addView(v,p);
    }
    private TextView action(String s,int color,int bg,View.OnClickListener click){
        TextView v=text(s,15,color,true);v.setGravity(Gravity.CENTER);
        v.setMinHeight(dp(48));v.setPadding(dp(16),0,dp(16),0);v.setBackground(box(bg,14));
        v.setOnClickListener(click);v.setFocusable(true);return v;
    }
    protected void onCreate(Bundle state){
        super.onCreate(state);
        names=getSharedPreferences("games",MODE_PRIVATE);
        render();
    }
    public void onConfigurationChanged(android.content.res.Configuration c){super.onConfigurationChanged(c);render();}
    private void render(){
        ScrollView scroll=new ScrollView(this);scroll.setBackgroundColor(BG);
        page=new LinearLayout(this);page.setOrientation(LinearLayout.VERTICAL);
        int pad=Math.max(dp(21),(getResources().getDisplayMetrics().widthPixels-dp(630))/2);
        page.setPadding(pad,dp(26),pad,dp(30));scroll.addView(page);setContentView(scroll);
        LinearLayout top=row();
        ImageView mark=new ImageView(this);mark.setImageDrawable(getApplicationInfo().loadIcon(getPackageManager()));
        top.addView(mark,dp(36),dp(36));
        top.addView(text("   Cell ARM Lab",19,INK,true),new LinearLayout.LayoutParams(0,-2,1));
        top.addView(action("Help",BLUE,CARD,v->help()));add(top,0);
        add(text("Game library",32,INK,true),20);
        add(text("ARM64    /    Experimental PS3 homebrew player",13,MUTED,false),3);
        TextView button=action(busy?"Reading file…":"＋   Import game",BG,MINT,v->choose());
        button.setEnabled(!busy);add(button,21);
        File[] all=getFilesDir().listFiles(f->f.getName().endsWith(".guest"));
        if(all==null)all=new File[0];
        Arrays.sort(all,(a,b)->Long.compare(b.lastModified(),a.lastModified()));
        if(all.length==0){
            TextView intro=text("Start with a trusted developer SELF or PowerPC64 ELF.\n\nPing Pong and Basicwater have been tested on the Zenfone Max Pro M1. Games are supplied separately.",16,INK,false);
            intro.setBackground(box(CARD,18));intro.setPadding(dp(20),dp(20),dp(20),dp(20));add(intro,22);
        }else{
            add(text("ON THIS DEVICE    /    "+all.length,12,MUTED,true),28);
            for(File guest:all)card(guest);
        }
        add(action("Run PowerPC self-test",BLUE,CARD,v->launch("diagnostic","PowerPC self-test",false)),24);
        add(text("Executable limit: under 32 MiB. Local ISO files must stay available. No encrypted titles or firmware. Only load files you trust.",13,MUTED,false),24);
    }
    private void card(File file){
        String key=file.getName().substring(0,64);
        String name=GuestFile.keyName(key,names.getString(key,"PowerPC program"));
        boolean flight=GuestFile.FLIGHT.equals(key),pong=GuestFile.PONG.equals(key);
        LinearLayout card=new LinearLayout(this);card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(18),dp(14),dp(18),dp(14));card.setBackground(box(CARD,18));
        LinearLayout header=row();
        header.addView(text(flight?"FLIGHT SIMULATOR":pong?"TABLE TENNIS":names.contains("disc-"+key)?"DISC  /  STARTUP TEST":"UNTESTED EXECUTABLE",12,flight?BLUE:pong?MINT:0xffffc77f,true),new LinearLayout.LayoutParams(0,-2,1));
        TextView more=action("•••",MUTED,CARD,v->details(file,name,key));
        more.setContentDescription("Details for "+name);header.addView(more);card.addView(header);
        LinearLayout body=row(),details=new LinearLayout(this);details.setOrientation(LinearLayout.VERTICAL);
        details.addView(text(name,22,INK,true));
        details.addView(text(String.format(Locale.ROOT,"%.2f MiB   ·   %s",file.length()/1048576.,flight?"3D preview":pong?"Single player":"Compatibility unknown"),13,MUTED,false));
        body.addView(details,new LinearLayout.LayoutParams(0,-2,1));
        TextView play=action(!flight&&!pong?"Test":"▶  Play",BG,flight?BLUE:MINT,v->launch(key,name,flight));
        play.setContentDescription("Play "+name);body.addView(play);card.addView(body);
        card.setPadding(dp(18),dp(3),dp(14),dp(20));add(card,12);
    }
    private void launch(String key,String name,boolean flight){
        if(busy)return;
        startActivity(new Intent(this,Player.class).putExtra("key",key).putExtra("name",name).putExtra("flight",flight).putExtra("disc",names.getString("disc-"+key,null)));
    }
    private void details(File file,String title,String key){
        new AlertDialog.Builder(this).setTitle(title).setMessage("Local copy • "+names.getString(key,"")+"\n\nSHA-256\n"+key+"\n\nRemoving this copy leaves your original file untouched.")
          .setPositiveButton("Close",null).setNeutralButton("Remove copy",(d,w)->{
              if(file.delete()){
                  String uri=names.getString("disc-"+key,null);
                  names.edit().remove(key).remove("disc-"+key).apply();
                  if(uri!=null)release(uri);
              }
              render();
          }).show();
    }
    private void release(String uri){
        if(names.getAll().containsValue(uri))return;
        try{getContentResolver().releasePersistableUriPermission(Uri.parse(uri),Intent.FLAG_GRANT_READ_URI_PERMISSION);}
        catch(SecurityException ignored){}
    }
    private void help(){
        new AlertDialog.Builder(this).setTitle("Using Cell ARM Lab").setMessage(
         "For a protected disc, select exactly two files together, the ISO and a trusted matching ELF. Matching headers do not verify code or guarantee gameplay.\n\nImport a trusted .self, .elf or EBOOT.BIN. ZIP reads the first matching executable or a forward-readable ISO. A local ISO 9660 image can supply PS3_GAME/USRDIR/EBOOT.BIN. Direct ISO imports support limited read-only disc access. ZIP imports copy only the executable. PKG installers are unsupported.\n\nPing Pong: hold the upper or lower left to move. Tap right for Cross. Top right is Circle. Select Başlat, then Bota Karşı.\n\nBasicwater: upper and lower right change throttle. The middle controls pitch. Hold the far left or the strip right of center to roll. Scenery is approximate and audio is off.\n\nPress Back while playing to pause or return to your library. The self-test runs a small PowerPC program and should print ARM PASS.").setPositiveButton("Done",null).show();
    }
    private String displayName(Uri uri){
        try(Cursor c=getContentResolver().query(uri,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)){
            if(c!=null&&c.moveToFirst()&&!c.isNull(0))return c.getString(0);
        }catch(RuntimeException ignored){}
        return "Selected file";
    }
    private void choose(){
        Intent pick=new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*").addCategory(Intent.CATEGORY_OPENABLE);
        pick.putExtra(Intent.EXTRA_ALLOW_MULTIPLE,true);
        try{startActivityForResult(pick,1);}catch(ActivityNotFoundException e){alert("Android's file picker is unavailable.");}
    }
    private void alert(String message){new AlertDialog.Builder(this).setTitle("Import report").setMessage(message).setPositiveButton("OK",null).show();}
    protected void onActivityResult(int code,int result,Intent data){
        super.onActivityResult(code,result,data);
        if(code!=1||result!=RESULT_OK||data==null||busy)return;
        List<Uri> list=new ArrayList<>();
        ClipData clips=data.getClipData();
        if(clips!=null)for(int i=0;i<clips.getItemCount();i++)list.add(clips.getItemAt(i).getUri());
        else if(data.getData()!=null)list.add(data.getData());
        busy=true;render();
        new Thread(()->{
            StringBuilder errors=new StringBuilder();
            Uri companion=null;
            if(list.size()==2){
                Uri iso=null,elf=null;
                for(Uri u:list){
                    String filename=displayName(u).toLowerCase(Locale.ROOT);
                    if(filename.endsWith(".iso"))iso=u;
                    if(filename.endsWith(".elf"))elf=u;
                }
                if(iso!=null&&elf!=null){list.remove(elf);companion=elf;}
            }
            for(Uri uri:list){
                File tmp=null;String name="Selected file";
                try{
                    try(Cursor c=getContentResolver().query(uri,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)){
                        if(c!=null&&c.moveToFirst()&&!c.isNull(0))name=c.getString(0);
                    }
                    tmp=File.createTempFile("import-",".part",getCacheDir());
                    String key;
                    try(ParcelFileDescriptor p=getContentResolver().openFileDescriptor(uri,"r");
                        FileInputStream stream=new ParcelFileDescriptor.AutoCloseInputStream(p)){
                        if(companion==null)key=GuestFile.copy(stream,name,tmp);
                        else try(ParcelFileDescriptor q=getContentResolver().openFileDescriptor(companion,"r");
                                 FileInputStream program=new ParcelFileDescriptor.AutoCloseInputStream(q)){
                            key=GuestFile.pair(stream,program,tmp);
                            name=displayName(companion).replaceFirst("(?i)\\.elf$","")+".iso";
                        }
                    }
                    File guest=new File(getFilesDir(),key+".guest");
                    if(name.toLowerCase(Locale.ROOT).endsWith(".iso")){
                        String old=names.getString("disc-"+key,null);
                        getContentResolver().takePersistableUriPermission(uri,Intent.FLAG_GRANT_READ_URI_PERMISSION);
                        if(!guest.exists()&&!tmp.renameTo(guest)){
                            release(uri.toString());throw new IOException("Cannot save executable.");
                        }
                        names.edit().putString(key,name).putString("disc-"+key,uri.toString()).apply();
                        if(old!=null&&!old.equals(uri.toString()))release(old);
                    }else if(guest.exists())errors.append(name+" is already in your library.\n");
                    else{
                        GuestFile.require(tmp.renameTo(guest),"Cannot save this copy.");
                        names.edit().putString(key,name).apply();
                    }
                }catch(Exception e){
                    errors.append(name+"\n"+(e.getMessage()==null?"Could not read the file.":e.getMessage())+"\n\n");
                }finally{if(tmp!=null)tmp.delete();}
            }
            runOnUiThread(()->{busy=false;if(!isDestroyed()){render();if(errors.length()>0)alert(errors.toString());}});
        },"import").start();
    }
}
