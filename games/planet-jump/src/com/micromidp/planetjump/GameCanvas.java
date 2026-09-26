/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 ohayoyogi */

package com.micromidp.planetjump;

import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Graphics;
import javax.microedition.media.Manager;

final class GameCanvas extends Canvas implements Runnable {
    private static final int TITLE = 0, PLAY = 1, OVER = 2;
    private static final int ORBIT = 0, FLY = 1;
    private static final int FP = 8, FRAME_MS = 40, PLAYER_R = 4;
    private static final int PLANETS = 8, ASTEROIDS = 5, PARTICLES = 24;
    private static final int[] STAR_X = {7,19,31,44,58,73,89,103,121,139,154,171,189,207,226,237};
    private static final int[] STAR_Y = {11,67,29,113,7,84,43,137,22,102,58,151,17,91,125,47};

    private final PlanetJumpMIDlet owner;
    private final Planet[] planets = new Planet[PLANETS];
    private final StageGenerator generator = new StageGenerator();
    private final ScoreStore store = new ScoreStore();
    private final int[] asteroidX = new int[ASTEROIDS], asteroidY = new int[ASTEROIDS];
    private final int[] particleX = new int[PARTICLES], particleY = new int[PARTICLES];
    private final int[] particleDX = new int[PARTICLES], particleDY = new int[PARTICLES];
    private final int[] particleLife = new int[PARTICLES];
    private volatile boolean running, paused;
    private Thread thread;
    private int state = TITLE, motion = ORBIT, tick, orbitAngle, orbitSpeed;
    private int current, progress, playerX, playerY, vx, vy, cameraY, targetCameraY;
    private int score, best, combo, invulnerable, shake, seed = 1237;
    private boolean sound = true, exitArmed;

    GameCanvas(PlanetJumpMIDlet midlet) {
        owner = midlet;
        setFullScreenMode(true);
        for (int i = 0; i < PLANETS; i++) planets[i] = new Planet();
        best = store.load();
    }

    synchronized void resumeGame() {
        paused = false;
        if (!running) { running = true; thread = new Thread(this); thread.start(); }
    }
    void pauseGame() { paused = true; }
    void stopGame() { running = false; }

    public void run() {
        long next = System.currentTimeMillis();
        while (running) {
            if (!paused) { synchronized (this) { update(); } repaint(); serviceRepaints(); }
            next += FRAME_MS;
            long sleep = next - System.currentTimeMillis();
            if (sleep < 1 || sleep > FRAME_MS) { sleep = 1; next = System.currentTimeMillis(); }
            try { Thread.sleep(sleep); } catch (InterruptedException ignored) {}
        }
    }

    private void newGame() {
        generator.reset(planets, getWidth(), getHeight());
        state = PLAY; motion = ORBIT; current = 0; progress = score = combo = cameraY = targetCameraY = 0;
        orbitAngle = 192; orbitSpeed = 3; invulnerable = 8; exitArmed = false;
        for (int i = 0; i < ASTEROIDS; i++) asteroidY[i] = 100000;
        for (int i = 0; i < PARTICLES; i++) particleLife[i] = 0;
        setOrbitPosition();
    }

    private void update() {
        tick++;
        updateParticles();
        if (state == TITLE) { orbitAngle = (orbitAngle + 2) & 255; return; }
        if (state == OVER) { if (shake > 0) shake--; return; }
        for (int i = 0; i < PLANETS; i++) planets[i].update();
        if (motion == ORBIT) {
            orbitAngle = (orbitAngle + orbitSpeed) & 255;
            setOrbitPosition();
        } else {
            playerX += vx; playerY += vy;
            if (invulnerable > 0) invulnerable--;
            checkLanding();
            checkAsteroids();
            int sy = (playerY >> FP) - cameraY;
            int sx = playerX >> FP;
            if (sx < -20 || sx > getWidth() + 20 || sy < -45 || sy > getHeight() + 45) gameOver();
        }
        targetCameraY = (playerY >> FP) - getHeight() * 2 / 3;
        cameraY += (targetCameraY - cameraY) / 5;
    }

    private void setOrbitPosition() {
        Planet p = planets[current];
        int r = p.radius + PLAYER_R + 2;
        playerX = (p.x + (Trig.cos(orbitAngle) * r >> 8)) << FP;
        playerY = (p.y + (Trig.sin(orbitAngle) * r >> 8)) << FP;
    }

    private void jump() {
        if (state != PLAY || motion != ORBIT) return;
        int speed = 5 + progress / 12; if (speed > 7) speed = 7;
        vx = Trig.cos(orbitAngle) * speed;
        vy = Trig.sin(orbitAngle) * speed;
        motion = FLY; invulnerable = 5; burst(playerX >> FP, playerY >> FP, 8);
        feedback(72, 45, 0);
    }

    private void checkLanding() {
        if (invulnerable > 0) return;
        int px = playerX >> FP, py = playerY >> FP;
        for (int i = 0; i < PLANETS; i++) {
            if (i == current) continue;
            Planet p = planets[i]; int dx = px - p.x, dy = py - p.y;
            int rr = p.radius + PLAYER_R;
            if (Rules.circlesTouch(dx, dy, rr)) {
                if (p.kind == Planet.SPIKED) { gameOver(); return; }
                int incoming = Trig.angleFor(vx, vy);
                current = i; motion = ORBIT; orbitAngle = Trig.angleFor(dx, dy);
                int tangent = (orbitAngle + 64) & 255;
                if (((incoming - tangent) & 255) > 128) orbitSpeed = -(3 + progress / 10);
                else orbitSpeed = 3 + progress / 10;
                if (orbitSpeed > 6) orbitSpeed = 6; if (orbitSpeed < -6) orbitSpeed = -6;
                combo++; if (combo > 5) combo = 5;
                int precision = dx * dx + dy * dy < (rr - 3) * (rr - 3) ? combo : 0;
                score += Rules.landingPoints(combo, precision != 0); progress++;
                if (score > best) { best = score; store.save(best); }
                burst(px, py, 16); feedback(84 + combo * 3, 60, 25);
                generator.recycle(planets, getWidth(), current, progress);
                spawnAsteroid(); invulnerable = 7; setOrbitPosition(); return;
            }
        }
    }

    private void spawnAsteroid() {
        if (progress < 14 || progress % 4 != 0) return;
        int slot = progress % ASTEROIDS;
        Planet p = planets[current];
        asteroidX[slot] = 12 + random(getWidth() - 24);
        asteroidY[slot] = p.y - 55 - random(70);
    }

    private void checkAsteroids() {
        if (progress < 14) return;
        int px = playerX >> FP, py = playerY >> FP;
        for (int i = 0; i < ASTEROIDS; i++) {
            int dx = px - asteroidX[i], dy = py - asteroidY[i];
            if (Rules.circlesTouch(dx, dy, 7)) { gameOver(); return; }
        }
    }

    private void gameOver() {
        if (state != PLAY) return;
        state = OVER; combo = 0; shake = 12; burst(playerX >> FP, playerY >> FP, PARTICLES);
        if (score > best) { best = score; store.save(best); }
        feedback(40, 180, 80);
    }

    protected void keyPressed(int keyCode) {
        int action = 0; try { action = getGameAction(keyCode); } catch (Exception ignored) {}
        boolean fire = action == FIRE || keyCode == KEY_NUM5;
        boolean leftSoft = keyCode == -6 || keyCode == -21;
        boolean rightSoft = keyCode == -7 || keyCode == -22 || keyCode == -12;
        if (keyCode == KEY_NUM0 && state == TITLE) { sound = !sound; return; }
        if (rightSoft) {
            if (state == TITLE) { if (exitArmed) owner.exit(); else exitArmed = true; }
            else { state = TITLE; exitArmed = false; }
            return;
        }
        if (fire || leftSoft) {
            exitArmed = false;
            if (state == TITLE || state == OVER) newGame(); else jump();
        }
    }

    protected synchronized void paint(Graphics g) {
        int w = getWidth(), h = getHeight();
        g.setColor(0x030817); g.fillRect(0, 0, w, h);
        drawStars(g, w, h);
        if (state == TITLE) { drawTitle(g, w, h); return; }
        int ox = shake > 0 ? ((tick & 1) == 0 ? 3 : -3) : 0;
        g.translate(ox, -cameraY);
        for (int i = 0; i < PLANETS; i++) drawPlanet(g, planets[i]);
        for (int i = 0; i < ASTEROIDS; i++) drawAsteroid(g, asteroidX[i], asteroidY[i]);
        drawParticles(g); drawPlayer(g, playerX >> FP, playerY >> FP, motion == FLY);
        g.translate(-ox, cameraY);
        g.setColor(0xffffff); g.drawString(String.valueOf(score), w / 2, 3, Graphics.TOP | Graphics.HCENTER);
        if (combo > 1) g.drawString("x" + combo, w - 5, 3, Graphics.TOP | Graphics.RIGHT);
        if (state == PLAY && progress == 0 && motion == ORBIT && aimedAtNext()) {
            // On the first safe planet, pulse exactly when the outward ray meets the
            // next planet. This is the tutorial: no sentence or locale is involved.
            if ((tick / 3 & 1) == 0) drawKeyIcon(g, w / 2, h - 28);
        }
        if (state == OVER) drawOver(g, w, h);
    }

    private void drawStars(Graphics g, int w, int h) {
        g.setColor(0x52658f);
        for (int i = 0; i < STAR_X.length; i++) {
            int x = STAR_X[i] * w / 240, y = (STAR_Y[i] * 2 + cameraY / 4) % h;
            if (y < 0) y += h; g.fillRect(x, y, (i & 3) == 0 ? 2 : 1, 1);
        }
    }

    private void drawTitle(Graphics g, int w, int h) {
        int cx = w / 2, cy = h * 2 / 3, r = h / 11;
        drawPlanetShape(g, cx, cy, r, Planet.NORMAL, 0);
        // A second planet and dotted outward trajectory tell the story without prose.
        int tx = w * 3 / 4, ty = h / 3;
        drawPlanetShape(g, tx, ty, r - 5, Planet.NORMAL, 70);
        g.setColor(0x8cdcff);
        for (int i = 1; i < 5; i++) g.fillRect(cx + i * (w / 18), cy - i * (h / 18), 2, 2);
        int phase = tick % 125, px, py, pr = r + 8;
        if (phase < 72) {
            int a = (phase * 3 + 80) & 255;
            px = cx + (Trig.cos(a) * pr >> 8); py = cy + (Trig.sin(a) * pr >> 8);
        } else if (phase < 112) {
            int n = phase - 72;
            int sx = cx + (Trig.cos(224) * pr >> 8), sy = cy + (Trig.sin(224) * pr >> 8);
            px = sx + (tx - sx) * n / 45; py = sy + (ty - sy) * n / 45;
        } else {
            px = tx; py = ty + r + 3;
        }
        drawPlayer(g, px, py, phase >= 72 && phase < 112);
        if ((tick / 10 & 1) == 0) drawKeyIcon(g, cx, h - 35);
        if (!sound) { g.setColor(0x777777); g.drawString("0/", 4, h - 4, Graphics.LEFT | Graphics.BOTTOM); }
    }

    private void drawOver(Graphics g, int w, int h) {
        g.setColor(0x030817); g.fillRect(w / 4, h / 3, w / 2, h / 3);
        g.setColor(0xffd45a); g.drawString(String.valueOf(score), w / 2, h / 2 - 28, Graphics.HCENTER | Graphics.BASELINE);
        g.setColor(0xffffff); g.drawString("* " + best, w / 2, h / 2, Graphics.HCENTER | Graphics.BASELINE);
        if ((tick / 8 & 1) == 0) drawKeyIcon(g, w / 2, h / 2 + 34);
    }

    private void drawKeyIcon(Graphics g, int x, int y) {
        g.setColor(0xffffff); g.drawRoundRect(x - 11, y - 10, 22, 20, 6, 6);
        g.fillTriangle(x - 3, y - 5, x - 3, y + 5, x + 5, y);
    }

    private boolean aimedAtNext() {
        Planet here = planets[current], next = null;
        for (int i = 0; i < PLANETS; i++) {
            if (planets[i].y < here.y && (next == null || planets[i].y > next.y)) next = planets[i];
        }
        if (next == null) return false;
        int wanted = Trig.angleFor(next.x - here.x, next.y - here.y);
        int difference = (orbitAngle - wanted) & 255;
        if (difference > 128) difference = 256 - difference;
        return difference < 13;
    }

    private void drawPlanet(Graphics g, Planet p) { drawPlanetShape(g, p.x, p.y, p.radius, p.kind, p.phase); }
    private void drawPlanetShape(Graphics g, int x, int y, int r, int kind, int phase) {
        g.setColor(kind == Planet.SPIKED ? 0xb54b54 : kind == Planet.CRUMBLING ? 0xb88752 : 0x416eb5);
        g.fillArc(x-r, y-r, r*2, r*2, 0, 360);
        g.setColor(0x78a6d8); g.drawArc(x-r+2, y-r+2, r*2-4, r*2-4, 20, 145);
        g.setColor(0x29446d); g.fillArc(x-r/2, y-r/3, r/2, r/3, 0, 360);
        if (kind == Planet.SPIKED) {
            g.setColor(0xffd45a);
            for (int a=0;a<256;a+=32) { int x1=x+(Trig.cos(a)*r>>8), y1=y+(Trig.sin(a)*r>>8);
                int x2=x+(Trig.cos(a)*(r+6)>>8), y2=y+(Trig.sin(a)*(r+6)>>8); g.drawLine(x1,y1,x2,y2); }
        }
    }

    private void drawPlayer(Graphics g, int x, int y, boolean flying) {
        g.setColor(0x7ef6ff); g.fillArc(x-PLAYER_R, y-PLAYER_R, PLAYER_R*2+1, PLAYER_R*2+1, 0, 360);
        g.setColor(0xffffff); g.fillRect(x-1, y-2, 2, 2);
        if (flying) { g.setColor(0x4b8ca8); g.drawLine(x, y, x-(vx>>7), y-(vy>>7)); }
    }
    private void drawAsteroid(Graphics g, int x, int y) { g.setColor(0x8a776b); g.fillArc(x-5,y-5,10,10,0,360); }
    private void burst(int x, int y, int count) {
        for (int i=0;i<PARTICLES && count>0;i++) if (particleLife[i]==0) {
            int a=random(256); particleX[i]=x<<FP; particleY[i]=y<<FP;
            particleDX[i]=Trig.cos(a)*(1+random(3)); particleDY[i]=Trig.sin(a)*(1+random(3));
            particleLife[i]=10+random(10); count--;
        }
    }
    private void updateParticles() { for(int i=0;i<PARTICLES;i++) if(particleLife[i]>0){particleX[i]+=particleDX[i];particleY[i]+=particleDY[i];particleLife[i]--;} }
    private void drawParticles(Graphics g) { g.setColor(0xffe67b); for(int i=0;i<PARTICLES;i++) if(particleLife[i]>0) g.fillRect(particleX[i]>>FP,particleY[i]>>FP,2,2); }
    private int random(int n) { seed=seed*1664525+1013904223; return ((seed>>>16)&0x7fff)%n; }
    private void feedback(int note, int duration, int vibration) {
        if (sound) try { Manager.playTone(note, duration, 70); } catch (Exception ignored) {}
        if (vibration > 0) try { Display.getDisplay(owner).vibrate(vibration); } catch (Exception ignored) {}
    }
}
