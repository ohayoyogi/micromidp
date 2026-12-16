// SPDX-License-Identifier: MIT
package com.micromidp.m3d;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import com.jblend.graphics.m3d.ActionTable;
import com.jblend.graphics.m3d.AffineTrans3D;
import com.jblend.graphics.m3d.Camera;
import com.jblend.graphics.m3d.Figure;
import com.jblend.graphics.m3d.Graphics3D;
import com.jblend.graphics.m3d.RenderContext3D;
import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.Font;

/** User-facing Wren viewer, built on the KDDIP system library, not a software fallback. */
final class WrenKddip {
    private static final String[] LABEL = {"01  HOVER","02  BANK","03  LEAP"};
    private static final int INK=0x0c192a, AQUA=0x6aeed0, PALE=0xe8f6ef, MUTED=0x729db1;
    private final ActionTable motions;
    private final Figure wren;
    private final Camera camera = new Camera(Camera.PERSPECTIVE_PROJECTION);
    private final RenderContext3D context = new RenderContext3D();
    private final AffineTrans3D view = new AffineTrans3D();
    private final Font title = Font.getFont(Font.FACE_MONOSPACE,Font.STYLE_BOLD,Font.SIZE_LARGE);
    private final Font text = Font.getFont(Font.FACE_MONOSPACE,Font.STYLE_PLAIN,Font.SIZE_SMALL);
    private final char[] counter = {'0','0'};
    private int frame, action, angle, distance;
    private boolean paused;

    WrenKddip() throws IOException {
        // Read through the MIDlet class loader, not a boot/ROM class.
        wren = new Figure(read("/wren.mbac"));
        motions = new ActionTable(read("/wren.mtra"));
        if (motions.getNumActions() != LABEL.length) throw new IOException("Wren actions");
        for (int i=0; i<LABEL.length; i++) {
            int frames=motions.getNumFrames(i);
            if (frames<1 || frames>99) throw new IOException("Wren frame count");
        }
        wren.setActionTable(motions);
        wren.setLighting(false);
        context.setCamera(camera);
        reset();
    }

    private byte[] read(String path) throws IOException {
        InputStream in = getClass().getResourceAsStream(path);
        if (in == null) throw new IOException(path);
        try {
            byte[] buffer = new byte[512];
            ByteArrayOutputStream data = new ByteArrayOutputStream(4096);
            int count;
            while ((count = in.read(buffer)) >= 0) {
                if (data.size() + count > 65536) throw new IOException("Wren resource size");
                data.write(buffer, 0, count);
            }
            return data.toByteArray();
        } finally { in.close(); }
    }

    private void reset() {
        paused=false;
        action=frame=0;
        angle=-236;
        distance=278;
    }

    void step(int held, int pressed) {
        if ((pressed & Scene.RESET)!=0) { reset(); return; }
        if ((pressed & Scene.FIRE)!=0) {
            action=(action+1)%motions.getNumActions(); frame=0;
        }
        if ((pressed & Scene.STAR)!=0) paused=!paused;
        if ((held&Scene.LEFT)!=0) angle-=32;
        if ((held&Scene.RIGHT)!=0) angle+=32;
        if ((held&Scene.UP)!=0) distance-=4;
        if ((held&Scene.DOWN)!=0) distance+=4;
        angle &= 4095;
        distance=Math.max(220,Math.min(440,distance));
        if (!paused && (pressed & Scene.FIRE)==0)
            frame = (frame + 1) % motions.getNumFrames(action);
    }

    void paint(Graphics g,int w,int h) {
        if (!(g instanceof Graphics3D))
            throw new IllegalStateException("Requires the microMIDP KDDIP profile");
        if (w<1 || h<1) return;
        final int l=g.getClipX(), t=g.getClipY(), cw=g.getClipWidth(), ch=g.getClipHeight();
        final int ox=(w-Math.min(w,h*3/4))/2, oy=h*43/100;
        final int viewW=w-2*ox, r=Math.min(viewW/3,h/4);
        final int bar=h*7/10;
        try {
            g.setColor(INK);
            g.fillRect(0,0,w,h);
            g.setColor(0x142f41);
            g.fillRect(ox,36,viewW,Math.max(1,bar-36));
            g.setColor(0x2c5964);
            for (int y=44;y<bar;y+=10)
                for (int x=ox+10;x<ox+viewW-8;x+=10) g.drawLine(x,y,x,y);
            g.setColor(0x477782);
            g.drawArc(w/2-r,oy-r,r*2,r*2,0,360);
            g.setColor(0x102635);
            g.fillArc(w/2-r*2/3,oy+r*8/10,r*4/3,Math.max(1,r/7),0,360);

            // Rx(-115) * Ry(angle). Runtime native engine applies this Q12
            // transform to the actual posed MBAC, then does clipping and Z.
            int sy=Fixed.sin(angle), cy=Fixed.cos(angle);
            int sp=Fixed.sin(-115), cp=Fixed.cos(-115);
            view.set(cy,0,sy,0,
                     sp*sy>>12,cp,-(sp*cy>>12),0,
                     -(cp*sy>>12),sp,cp*cy>>12,distance);
            camera.setViewTransform(view);
            int focal=Math.max(1,viewW*96/100);
            camera.setPerspectiveWH(32,2000,Math.max(1,w*32/focal),
                    Math.max(1,h*32/focal));
            context.setClipRect(ox,36,viewW,Math.max(1,bar-36));
            context.setScreenCenter(w/2,oy);
            Graphics3D native3d=(Graphics3D)g;
            native3d.setRenderContext(context);
            wren.setActionIndex(action);
            wren.setActionFrame(frame << 16); // integer count, 16.16 argument
            native3d.drawFigure(wren,true);
            native3d.flush();

            g.setColor(INK);
            g.fillRect(0,bar,w,h-bar);
            g.setColor(PALE);
            g.setFont(title);
            g.drawString("WREN",10,1,Graphics.TOP|Graphics.LEFT);
            g.setColor(AQUA);
            g.setFont(text);
            g.drawString("KDDIP 3.0",w-10,11,Graphics.TOP|Graphics.RIGHT);
            g.setFont(title);
            g.setColor(PALE);
            g.drawString(LABEL[action],10,bar+3,Graphics.TOP|Graphics.LEFT);
            g.setFont(text);
            g.setColor(paused ? 0xffb15f : AQUA);
            if (w>=184)
                g.drawString(paused?"PAUSED":"PLAY",w-10,bar+9,Graphics.TOP|Graphics.RIGHT);
            int y=bar+title.getHeight()+8;
            g.setColor(MUTED);
            g.fillRect(10,y,Math.max(1,w-20),1);
            g.setColor(AQUA);
            g.fillRect(10,y,Math.max(1,frame*(w-20)/motions.getNumFrames(action)),2);
            g.setColor(PALE);
            g.drawString("5 MOTION   # RACE",10,y+8,Graphics.TOP|Graphics.LEFT);
            g.drawString("4/6 TURN  2/8 ZOOM",10,y+9+text.getHeight(),Graphics.TOP|Graphics.LEFT);
            g.setColor(MUTED);
            counter[0]=(char)('0'+frame/10); counter[1]=(char)('0'+frame%10);
            if (w>=200) g.drawChars(counter,0,2,w-11,y+8,Graphics.TOP|Graphics.RIGHT);
        } finally {
            g.setClip(l,t,cw,ch);
        }
    }
}
