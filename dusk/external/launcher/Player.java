package org.cellarmlab.player;

import android.app.*;
import android.content.*;
import android.graphics.*;
import android.os.*;
import android.util.Log;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.nio.*;
import java.nio.channels.FileChannel;
import java.util.concurrent.atomic.AtomicInteger;

public final class Player extends Activity implements SurfaceHolder.Callback {
    static {System.loadLibrary("cell");}
    private static native String attach(Surface surface);
    private static native String step(ByteBuffer first,int input,int fd,int stick);
    private static native int[] profile(int[] offsets);
    private static native int pcm(short[] samples);
    private final short[] samples=new short[8192];
    private android.media.AudioTrack track;
    private boolean muted;
    private long deadline;
    private void sound(){
        int count=pcm(samples);
        if(count==0||muted)return;
        try{
            if(track==null){
                int mask=android.media.AudioFormat.CHANNEL_OUT_STEREO;
                int fmt=android.media.AudioFormat.ENCODING_PCM_16BIT;
                int capacity=Math.max(16384,android.media.AudioTrack.getMinBufferSize(48000,mask,fmt));
                track=new android.media.AudioTrack(android.media.AudioManager.STREAM_MUSIC,48000,mask,fmt,capacity,android.media.AudioTrack.MODE_STREAM);
                track.play();
            }
            int wrote=track.write(samples,0,count,android.media.AudioTrack.WRITE_NON_BLOCKING);
            if(wrote<0)muted=true;
        }catch(RuntimeException ex){muted=true;Log.w("CellPlayer","Audio unavailable",ex);}
    }
    private File cacheFile(){return new File(getCacheDir(),key+".ppe-v1");}
    private void restoreProfile(){
        if(diagnostic)return;
        try(DataInputStream in=new DataInputStream(new BufferedInputStream(new FileInputStream(cacheFile())))){
            int n=in.readInt();
            if(n<1||n>16384)return;
            int[] offsets=new int[n];
            for(int i=0;i<n;i++)offsets[i]=in.readInt();
            profile(offsets);
        }catch(IOException ignored){}
    }
    private void saveProfile(){
        if(diagnostic||!started||disc==null)return;
        int[] offsets=profile(null);
        if(offsets.length==0)return;
        File dest=cacheFile(),tmp=new File(dest.getPath()+".tmp");
        try(DataOutputStream out=new DataOutputStream(new BufferedOutputStream(new FileOutputStream(tmp)))){
            out.writeInt(offsets.length);
            for(int off:offsets)out.writeInt(off);
        }catch(IOException ex){return;}
        if(!tmp.renameTo(dest))Log.w("CellPlayer","Profile save failed");
    }
    private volatile int stick=0x00800080;
    private boolean discControls;
    private ParcelFileDescriptor disc;
    private final HandlerThread emulation=new HandlerThread("ARM64 guest");
    private Handler worker;
    private boolean diagnostic,flight,stopped,started,connected,foreground;
    private volatile boolean paused;
    private volatile int held,keys;
    private final AtomicInteger edges=new AtomicInteger();
    private TextView status;
    private String key,title;
    private volatile String rate="";
    private long epoch;
    private int frames;
    private void immersive(){
        getWindow().getDecorView().setSystemUiVisibility(5894);
    }
    public void onWindowFocusChanged(boolean focus){super.onWindowFocusChanged(focus);if(focus)immersive();}
    protected void onCreate(Bundle state){
        super.onCreate(state);
        key=getIntent().getStringExtra("key");
        title=getIntent().getStringExtra("name");
        flight=getIntent().getBooleanExtra("flight",false);
        discControls=getIntent().hasExtra("disc")&&getIntent().getStringExtra("disc")!=null&&!flight&&!GuestFile.PONG.equals(key);
        diagnostic="diagnostic".equals(key);
        if(!diagnostic&&(key==null||!key.matches("[a-f0-9]{64}"))){finish();return;}
        emulation.start();worker=new Handler(emulation.getLooper());
        immersive();getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        FrameLayout root=new FrameLayout(this);root.setBackgroundColor(Color.BLACK);
        SurfaceView display=new SurfaceView(this);
        display.getHolder().setFixedSize(1280,720);
        display.getHolder().addCallback(this);
        root.addView(display,new FrameLayout.LayoutParams(-1,-1,Gravity.CENTER));
        root.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob)->{
            int w=r-l,h=b-t;
            if(w==0||h==0)return;
            FrameLayout.LayoutParams lp=(FrameLayout.LayoutParams)display.getLayoutParams();
            int fitW=Math.min(w,h*16/9),fitH=Math.min(h,w*9/16);
            if(lp.width!=fitW||lp.height!=fitH){lp.width=fitW;lp.height=fitH;display.setLayoutParams(lp);}
        });
        root.setOnTouchListener((v,event)->input(v,event));
        status=new TextView(this);status.setTextColor(0xffecf6ff);status.setTextSize(17);
        status.setText("Loading "+title+"…");status.setGravity(Gravity.CENTER);
        root.addView(status,new FrameLayout.LayoutParams(-2,-2,Gravity.CENTER));
        setContentView(root);
    }
    private int control(float x,float y){
        if(flight){
            if(x>.72f)return y<.5f?8:4;
            if(x<.16f)return 0x800000;
            if(x>.56f)return 0x200000;
            return y<.5f?0x100000:0x400000;
        }
        return x<.45f?(y<.5f?0x100000:0x400000):x>.85f&&y<.25f?32:64;
    }
    private boolean input(View v,MotionEvent e){
        int a=e.getActionMasked(),mask=0;
        int axis=0x00800080;
        if(a!=MotionEvent.ACTION_UP&&a!=MotionEvent.ACTION_CANCEL){
            for(int i=0;i<e.getPointerCount();i++){
                if(a==MotionEvent.ACTION_POINTER_UP&&i==e.getActionIndex())continue;
                float x=e.getX(i)/v.getWidth(),y=e.getY(i)/v.getHeight();
                if(discControls&&x<.45f){
                    int sx=Math.max(0,Math.min(255,Math.round(128+800*(x-.225f))));
                    int sy=Math.max(0,Math.min(255,Math.round(128+400*(y-.5f))));
                    axis=(sx<<16)|sy;
                }else if(discControls&&y<.23f&&x<.62f)mask|=0x80000;
                else if(discControls&&y>.76f&&x>.82f)mask|=16;
                else if(discControls&&y>.76f&&x<.65f)mask|=128;
                else mask|=control(x,y);
            }
        }
        if(a==MotionEvent.ACTION_DOWN||a==MotionEvent.ACTION_POINTER_DOWN){
            final int pressed=mask;
            edges.getAndUpdate(old->old|pressed);
        }
        stick=axis;held=mask;
        return true;
    }
    public boolean dispatchKeyEvent(KeyEvent e){
        int bit;
        switch(e.getKeyCode()){
        case KeyEvent.KEYCODE_DPAD_UP:bit=0x100000;break;
        case KeyEvent.KEYCODE_DPAD_DOWN:bit=0x400000;break;
        case KeyEvent.KEYCODE_DPAD_LEFT:bit=0x800000;break;
        case KeyEvent.KEYCODE_DPAD_RIGHT:bit=0x200000;break;
        case KeyEvent.KEYCODE_BUTTON_A:bit=64;break;
        case KeyEvent.KEYCODE_BUTTON_B:bit=32;break;
        case KeyEvent.KEYCODE_BUTTON_X:bit=128;break;
        case KeyEvent.KEYCODE_BUTTON_Y:bit=16;break;
        case KeyEvent.KEYCODE_BUTTON_START:bit=0x80000;break;
        case KeyEvent.KEYCODE_BUTTON_R1:bit=8;break;
        case KeyEvent.KEYCODE_BUTTON_L1:bit=4;break;
        default:return super.dispatchKeyEvent(e);
        }
        if(e.getAction()==KeyEvent.ACTION_DOWN){keys|=bit;edges.getAndUpdate(old->old|bit);}
        else keys&=~bit;
        return true;
    }
    private void report(String s){
        stopped=true;
        Log.i("CellPlayer","Stopped after "+frames+" frames");
        runOnUiThread(()->{
            if(isFinishing()||isDestroyed())return;
            status.setVisibility(View.GONE);
            String summary=diagnostic?s:s+"\n\nFrames presented: "+frames;
            new AlertDialog.Builder(this).setTitle(title).setMessage(summary)
              .setCancelable(false).setPositiveButton("Return to library",(d,w)->finish()).show();
        });
    }
    private void schedule(){
        worker.removeCallbacks(draw);
        if(!stopped&&connected&&foreground&&!paused)worker.post(draw);
    }
    private final Runnable draw=new Runnable(){
        public void run(){
            if(!connected||stopped||!foreground||paused)return;
            long begin=SystemClock.uptimeMillis();
            try{
                ByteBuffer data=null;
                if(!started){
                    if(diagnostic){
                        try(InputStream in=getAssets().open("test.ppc")){
                            data=ByteBuffer.allocateDirect(256*1024);
                            byte[] block=new byte[8192];
                            for(int n;(n=in.read(block))!=-1;)data.put(block,0,n);
                            data.flip();
                            data=data.slice();
                        }
                    }else try(FileInputStream stream=openFileInput(key+".guest")){
                        FileChannel c=stream.getChannel();
                        data=c.map(FileChannel.MapMode.READ_ONLY,0,c.size());
                    }
                    String uri=getIntent().getStringExtra("disc");
                    if(uri!=null){
                        disc=getContentResolver().openFileDescriptor(android.net.Uri.parse(uri),"r");
                        if(disc==null){report("Disc unavailable. Import the ISO again.");return;}
                    }
                    if(disc!=null)restoreProfile();
                    started=true;
                }
                String error=step(data,held|keys|edges.getAndSet(0),disc==null?-1:disc.getFd(),stick);
                if(disc!=null)sound();
                if("".equals(error)){schedule();return;}
                if(error!=null){report(error);return;}
                long now=SystemClock.uptimeMillis();
                if(frames++==0){
                    epoch=now;
                    runOnUiThread(()->status.setVisibility(View.GONE));
                    Log.i("CellPlayer","First guest flip");
                }else if(frames%30==1){
                    rate=String.format(java.util.Locale.ROOT,"%.1f FPS",30000.0/Math.max(1,now-epoch));
                    Log.i("CellPlayer","Frames "+frames+", ms per 30: "+(now-epoch));epoch=now;
                }
                if(frames%120==30)saveProfile();
                // Bound catch-up to one display interval. Slow frames run immediately.
                if(deadline==0||now>deadline+17)deadline=now;
                else deadline+=16+(frames%3==0?0:1);
                if(!paused)worker.postAtTime(this,Math.max(now,deadline));
            }catch(Exception e){report("Cannot open the game or disc. Restore the file or import it again.");}
        }
    };
    public void surfaceCreated(SurfaceHolder holder){
        Surface surface=holder.getSurface();
        worker.post(()->{
            if(!surface.isValid())return;
            String error=attach(surface);
            if(error!=null){report(error);return;}
            connected=true;schedule();
        });
    }
    public void surfaceChanged(SurfaceHolder holder,int fmt,int w,int h){}
    public void surfaceDestroyed(SurfaceHolder holder){
        if(worker!=null)worker.post(()->{connected=false;attach(null);schedule();});
    }
    protected void onResume(){super.onResume();if(worker!=null)worker.post(()->{foreground=true;if(track!=null)track.play();schedule();});}
    protected void onPause(){
        stick=0x00800080;held=keys=0;edges.set(0);
        if(worker!=null)worker.post(()->{foreground=false;saveProfile();deadline=0;if(track!=null){track.pause();track.flush();}schedule();});
        super.onPause();
    }
    public void onBackPressed(){
        if(paused||stopped){finish();return;}
        worker.post(this::saveProfile);
        paused=true;stick=0x00800080;held=keys=0;edges.set(0);
        String guide=discControls?"Left area: analog movement\nRight: Cross • top right: Circle\nTop center: Start\nBottom center: Square • bottom right: Triangle":flight?"Upper right: throttle up\nLower right: throttle down\nMiddle: pitch up or down\nFar left: roll left\nRight of center: roll right":"Left side: up or down\nRight side: Cross / confirm\nTop right corner: Circle / back";
        new AlertDialog.Builder(this).setTitle("Paused  ·  "+title).setMessage(guide+(rate.isEmpty()?"":"\n\nLast 30 frames: "+rate))
          .setNegativeButton("Library",(d,w)->finish()).setPositiveButton("Resume",null)
          .setOnDismissListener(d->{if(!isFinishing()){immersive();paused=false;worker.post(this::schedule);}}).show();
    }
    protected void onDestroy(){
        super.onDestroy();
        // Native state is process-local. Discard all guest memory before the next launch.
        android.os.Process.killProcess(android.os.Process.myPid());
    }
}
